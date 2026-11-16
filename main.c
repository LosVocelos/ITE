// Pico 2 W: reads a DS18B20, a DHT11 and a BH1750 and reports them over the USB
// serial console, while keeping a Wi-Fi connection up.
//
// Layout:
//   app_config.h   pins, timing knobs, team name
//   onewire/       1-Wire bus driver (PIO or bit-bang)
//   ds18b20/       sensor commands, scratchpad, CRC
//   dht11/         humidity + temperature, timed by its own PIO program
//   bh1750/        ambient light on I2C
//   wifi/          CYW43 bring-up, scan, association, clock
//   telemetry/     all readings as one JSON message
//   mqtt/          that message to the broker

#include <stdio.h>
#include <stdlib.h>     // setenv()
#include <time.h>

#include "pico/stdlib.h"
#include "pico/time.h"
#include "pico/util/datetime.h"

#include "app_config.h"
#include "bh1750.h"
#include "ds18b20.h"
#include "dht11.h"
#include "mqtt_out.h"
#include "onewire.h"
#include "telemetry.h"
#include "wifi.h"

// Waits out a period with the CPU idle rather than spinning, and still keeps the
// stack moving: pico_cyw43_arch_lwip_poll has no thread of its own, and
// cyw43_arch_wait_for_work_until() sleeps until either this deadline or the driver
// having work to do, whichever comes first.

static void idle_to_absolute(absolute_time_t deadline) {
    do {
        wifi_poll();
        cyw43_arch_wait_for_work_until(deadline);
    } while (!time_reached(deadline));
}

static void idle_ms(uint32_t ms) {
    absolute_time_t deadline = make_timeout_time_ms(ms);
    idle_to_absolute(deadline);
}

static void blink_leds(void) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    gpio_put(LED_PIN, true);
    idle_ms(100);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
    gpio_put(LED_PIN, false);
}

// The three below print only why a sensor has nothing to say, and only when that
// changes: the message is the output now, so a reading costs no line, a sensor that
// stays unplugged costs one line, and a contact that flakes keeps mentioning itself.
// Seeding the last status with OK means a sensor that has been fine all along is
// silent from the first round.
static void warn_ds18b20(ds18b20_status_t status) {
    static ds18b20_status_t previous = DS18B20_OK;

    if (status != previous) {
        printf("[DS18B20] %s (GPIO %d)\n", ds18b20_status_text(status), DS18B20_PIN);
        previous = status;
    }
}

static void warn_dht11(dht11_status_t status) {
    static dht11_status_t previous = DHT11_OK;

    if (status != previous) {
        printf("[DHT11] %s (GPIO %d)\n", dht11_status_text(status), DHT11_PIN);
        previous = status;
    }
}

static void warn_bh1750(bh1750_status_t status) {
    static bh1750_status_t previous = BH1750_OK;

    if (status != previous) {
        printf("[BH1750] %s (GPIO %d/%d, address 0x%02X)\n",
               bh1750_status_text(status), BH1750_SDA_PIN, BH1750_SCL_PIN,
               BH1750_I2C_ADDRESS);
        previous = status;
    }
}

// What the sensors said last. The loop samples each of them as often as that sensor
// allows, so a report takes what is here instead of starting measurements of its own
// and waiting for them: the oldest number in a message is then one sample period
// old, not one report period.
//
// A reading that has gone bad is taken out again rather than kept, so a message
// never sends the temperature of a sensor that was unplugged a minute ago.
typedef struct {
    float ds18b20_c;
    float dht11_c;
    float humidity_percent;
    float illuminance_lx;

    bool have_ds18b20;
    bool have_dht11;        // covers both numbers it gives
    bool have_illumination;
} readings_t;

// The readings of one instant as one team message: put on the console, and handed to
// the broker as exactly the same string.
static void send_team_message(const readings_t *readings) {
    char timestamp[32];
    const char *stamp = NULL;

    if (wifi_time_is_set()) {
        struct timespec now;
        struct tm broken_down;

        if (get_time_utc(&now) == 0) {
            pico_localtime_r(&now.tv_sec, &broken_down);

            // Everything but the microseconds: strftime can print the calendar time
            // and has no conversion for a fraction of a second. It returns 0 when the
            // buffer cannot hold the date, and half a timestamp must not leave here as
            // a whole one.
            size_t used = strftime(timestamp, sizeof(timestamp), "%FT%T.", &broken_down);
            int tail = used > 0 ? snprintf(timestamp + used, sizeof(timestamp) - used,
                                           "%06ld", (long)(now.tv_nsec / 1000))
                                : 0;
            if (used > 0 && tail > 0) {
                stamp = timestamp;
            }
        }
    }

    telemetry_t message = {
        .team_name = TEAM_NAME,
        .timestamp = stamp,

        // The DS18B20 is the thermometer of this board; when it is not answering,
        // the DHT11's own number stands in for it - see the note about that in
        // README.md. Neither there means no temperature key at all.
        .temperature_c = readings->have_ds18b20 ? readings->ds18b20_c : readings->dht11_c,
        .has_temperature = readings->have_ds18b20 || readings->have_dht11,

        .humidity_percent = readings->humidity_percent,
        .has_humidity = readings->have_dht11,

        .illumination_lx = (int)(readings->illuminance_lx + 0.5f),   // lux is never negative
        .has_illumination = readings->have_illumination,
    };

    char json[TELEMETRY_MAX_LEN];
    telemetry_format(&message, json, sizeof(json));

    puts(json);
    mqtt_out_publish(json);
}

// One round of measuring: everything is started first and picked up afterwards, so
// the round costs the slowest sensor's time rather than the sum of them - the DHT11's
// 25 ms and the BH1750's 120 ms land inside the DS18B20's 750 ms.
//
// That 750 ms is waited out rather than polled, and that is the parts' fault and not
// ours: a DS18B20 powered from VDD shows nothing on the bus while it converts - the
// completion signalling the datasheet describes exists only for parasite-powered
// buses - and a BH1750 has no status register to ask about at all. The DHT11 is the
// one that does answer while it works, and dht11_read() polls its five bytes and
// returns as soon as they are in.
static void measure_all(readings_t *readings, bool bus_ok, bool dht11_ok) {
    if (dht11_ok) {
        dht11_start_measurement();
    }
    bh1750_start_measurement();

    ds18b20_status_t ds_status = bus_ok ? ds18b20_start_conversion() : DS18B20_NO_SENSOR;
    idle_ms(DS18B20_CONVERT_MS);

    if (ds_status == DS18B20_OK) {
        ds_status = ds18b20_read(&readings->ds18b20_c);
    }
    readings->have_ds18b20 = ds_status == DS18B20_OK;
    warn_ds18b20(ds_status);

    if (dht11_ok) {
        dht11_reading_t reading;
        dht11_status_t dht_status = dht11_read(&reading);

        readings->have_dht11 = dht_status == DHT11_OK;
        if (readings->have_dht11) {
            readings->humidity_percent = reading.humidity_percent;
            readings->dht11_c = reading.temperature_c;
        }
        warn_dht11(dht_status);
    }

    float illuminance = 0.0f;
    bh1750_status_t light_status = bh1750_read(&illuminance);

    readings->have_illumination = light_status == BH1750_OK;
    if (readings->have_illumination) {
        readings->illuminance_lx = illuminance;
    }
    warn_bh1750(light_status);
}

int main(void) {
    stdio_init_all();

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    sleep_ms(5000);
    printf("Initializing...\n");

    // A dead network is not a reason to stop measuring temperatures, so the
    // result is only reported, not acted upon.
    wifi_connect();

    // Reading the scratchpad takes a few milliseconds, and the driver spends
    // that waiting on the bus rather than sleeping. Handing the wait over to
    // wifi_poll() keeps the stack moving without idle_ms() having to cover the
    // transfers as well. Installed only once the Wi-Fi stack is up, because
    // cyw43_arch_poll() is not usable before it is initialised.
    onewire_set_idle_hook(wifi_poll);

    // False only when the bus itself is unusable (stuck low, or no free
    // state machine), which a reset pulse would report the same way anyway.
    bool bus_ok = ds18b20_init();
    bool dht11_ok = dht11_init(DHT11_PIN);
    // No result to check: the sensor announces itself through the status of every
    // read, and is asked again on each one, so it can show up later.
    bh1750_init(BH1750_I2C, BH1750_SDA_PIN, BH1750_SCL_PIN, BH1750_I2C_ADDRESS);

    readings_t readings = {0};

    // Which zone the clock's UTC time is printed in. For the format see
    // https://ftp.gnu.org/old-gnu/Manuals/glibc-2.2.3/html_node/libc_431.html, or
    // copy one from https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
    // setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);

    // One round, one message, one wait. The five seconds at the top of main are more
    // than the second of warm-up the DHT11 asks for, so this starts straight away and
    // the first message goes out at once - without a timestamp if NTP has not
    // answered by then, which is what leaving the key out is for.
    
    // Wait for the first NTP answer, but only so long. A network that lets the board
    // associate and then ignores NTP - UDP 123 is filtered on plenty of faculty
    // networks - would otherwise stop the sensors for good, and a message without a
    // timestamp key is a smaller loss than no message at all. Once the clock does
    // arrive, the key comes back on its own.
    absolute_time_t clock_due = make_timeout_time_ms(NTP_FIRST_SYNC_WAIT_MS);
    while (!wifi_time_is_set() && !time_reached(clock_due)) {
        idle_ms(100);
    }
    
    absolute_time_t wakeup = get_absolute_time();
    while (true) {

        measure_all(&readings, bus_ok, dht11_ok);
        send_team_message(&readings);

        blink_leds();

        // What the round took comes off the wait instead of being added to it, so the
        // time between two messages is REPORT_PERIOD_MS and not that plus the second
        // the sensors needed - and it is measured from the start of the round rather
        // than from its end, so a round that is sometimes slower does not push the
        // next one along either. A round that ever outgrew the period simply starts
        // the next one immediately.
        absolute_time_t next_wakeup = delayed_by_ms(wakeup, REPORT_PERIOD_MS);
        if (time_reached(next_wakeup)) {
            next_wakeup = get_absolute_time();
        }
        idle_to_absolute(next_wakeup);
        wakeup = next_wakeup;
    }

    return 0;
}
