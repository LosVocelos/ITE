// Pico 2 W: reads a DS18B20, a DHT11 and a BH1750 once per period, prints one JSON
// message and publishes it over MQTT, keeping Wi-Fi and the clock up in between.
//
//   app_config.h   pins, timing knobs, broker, team name
//   onewire/       1-Wire bus driver (PIO)      ds18b20/  its commands and CRC
//   dht11/         humidity + temperature       bh1750/   ambient light on I2C
//   wifi/          CYW43 bring-up, scan, join, clock
//   telemetry/     readings as one JSON message mqtt/    ... to the broker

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

// Idle rather than spin, and keep the stack moving while doing it: this lwIP
// configuration has no thread, so cyw43_arch_poll() is what runs the scan, the clock and
// the MQTT callbacks.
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

// The three below print only why a sensor has nothing to say, and only when that changes:
// the message is the output now, so a reading costs no line and a sensor that stays
// unplugged costs one. Seeding the previous status with OK keeps a happy sensor silent.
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

// What the sensors said last. A message takes what is here rather than measuring of its
// own, so the oldest number in it is one sample period old, not one report period. A
// reading that goes bad is dropped again, so a message cannot carry the temperature of a
// sensor that was unplugged a minute ago.
typedef struct {
    float ds18b20_c;
    float dht11_c;
    float humidity_percent;
    float illuminance_lx;

    bool have_ds18b20;
    bool have_dht11;        // covers both numbers it gives
    bool have_illumination;
} readings_t;

static void send_team_message(const readings_t *readings) {
    char timestamp[32];
    const char *stamp = NULL;

    if (wifi_time_is_set()) {
        struct timespec now;
        struct tm broken_down;

        if (get_time_utc(&now) == 0) {
            pico_localtime_r(&now.tv_sec, &broken_down);

            // strftime has no conversion for a fraction of a second, so the microseconds
            // are appended by hand. It returns 0 when the buffer is too small, and half a
            // timestamp must not leave here as a whole one.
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

        // The DS18B20 is this board's thermometer; the DHT11's own number stands in when
        // it is not answering (the BH1750 has no temperature to give at all).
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

// One round: everything is started first and collected afterwards, so the round costs the
// slowest sensor rather than the sum - the DHT11's 25 ms and the BH1750's 120 ms land
// inside the DS18B20's 750 ms. That 750 ms is waited out, not polled, because a VDD-powered
// DS18B20 shows nothing on the bus while it converts (the completion signalling in the
// datasheet is parasite-power only) and a BH1750 has no status register to ask.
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
    sleep_ms(5000);          // also covers the DHT11's second of warm-up
    printf("Initializing...\n");

    // A dead network is not a reason to stop measuring temperatures, so the result is
    // reported and not acted upon.
    wifi_connect();

    // A scratchpad read spends milliseconds waiting on the bus; handing that wait to
    // wifi_poll() keeps the stack moving. Only once the stack is up, since
    // cyw43_arch_poll() is not usable before cyw43_arch_init().
    onewire_set_idle_hook(wifi_poll);

    bool bus_ok = ds18b20_init();
    bool dht11_ok = dht11_init(DHT11_PIN);
    bh1750_init(BH1750_I2C, BH1750_SDA_PIN, BH1750_SCL_PIN, BH1750_I2C_ADDRESS);

    readings_t readings = {0};

    // Uncomment to print the timestamp in a zone instead of UTC; the string is from
    // https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
    // setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);

    // Wait for the first NTP answer, but only so long: UDP/123 is filtered on plenty of
    // networks and the sensors must not stop for that. A message with no timestamp key is
    // the smaller loss, and the key comes back by itself when the clock lands.
    absolute_time_t clock_due = make_timeout_time_ms(NTP_FIRST_SYNC_WAIT_MS);
    while (!wifi_time_is_set() && !time_reached(clock_due)) {
        idle_ms(100);
    }

    absolute_time_t wakeup = get_absolute_time();
    while (true) {
        measure_all(&readings, bus_ok, dht11_ok);
        send_team_message(&readings);
        blink_leds();

        // The round's own time comes off the wait instead of being added to it, and the
        // next deadline is counted from this round's start, so the messages are
        // REPORT_PERIOD_MS apart whatever a slow round does. One that ever outgrew the
        // period simply starts the next at once.
        absolute_time_t next_wakeup = delayed_by_ms(wakeup, REPORT_PERIOD_MS);
        if (time_reached(next_wakeup)) {
            next_wakeup = get_absolute_time();
        }
        idle_to_absolute(next_wakeup);
        wakeup = next_wakeup;
    }

    return 0;
}
