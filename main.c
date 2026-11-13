// Pico 2 W: reads a DS18B20, a DHT11 and a BH1750 and reports them over the USB
// serial console, while keeping a Wi-Fi connection up.
//
// Layout:
//   app_config.h   pins, credentials, timing knobs
//   onewire/       1-Wire bus driver (PIO or bit-bang)
//   ds18b20/       sensor commands, scratchpad, CRC
//   dht11/         humidity + temperature, timed by its own PIO program
//   bh1750/        ambient light on I2C
//   wifi/          CYW43 bring-up and association

#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/time.h"

#include "app_config.h"
#include "bh1750.h"
#include "ds18b20.h"
#include "dht11.h"
#include "onewire.h"
#include "wifi.h"

// Waits out a period while still servicing the Wi-Fi stack.
static void idle_ms(uint32_t ms) {
    absolute_time_t deadline = make_timeout_time_ms(ms);
    while (!time_reached(deadline)) {
        wifi_poll();
    }
}

static void blink_leds(void) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    gpio_put(LED_PIN, true);
    sleep_ms(100);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
    gpio_put(LED_PIN, false);
}

// Prints a reading, plus the reason whenever the situation changes. A sensor
// that stays unplugged therefore costs one line rather than two per second,
// while a flapping CRC keeps reporting, because each occurrence is news.
static void report(ds18b20_status_t status, float temperature) {
    static bool have_previous = false;
    static ds18b20_status_t previous;

    if (!have_previous || status != previous) {
        printf("[DS18B20] %s (GPIO %d)\n", ds18b20_status_text(status), DS18B20_PIN);
        previous = status;
        have_previous = true;
    }

    if (status == DS18B20_OK) {
        printf("Temperature: %.2f °C  (%.2f °F)\n",
               temperature, (temperature * 9.0f / 5.0f) + 32.0f);
    }
}

static void report_dht11(dht11_status_t status, const dht11_reading_t *reading) {
    static bool have_previous = false;
    static dht11_status_t previous;

    if (!have_previous || status != previous) {
        printf("[DHT11] %s (GPIO %d)\n", dht11_status_text(status), DHT11_PIN);
        previous = status;
        have_previous = true;
    }

    if (status == DHT11_OK) {
        printf("Humidity: %.1f %%  Temperature: %.1f °C\n",
               reading->humidity_percent, reading->temperature_c);
    }
}

static void report_bh1750(bh1750_status_t status, float illuminance_lx) {
    static bool have_previous = false;
    static bh1750_status_t previous;

    if (!have_previous || status != previous) {
        printf("[BH1750] %s (GPIO %d/%d, address 0x%02X)\n",
               bh1750_status_text(status), BH1750_SDA_PIN, BH1750_SCL_PIN,
               BH1750_I2C_ADDRESS);
        previous = status;
        have_previous = true;
    }

    if (status == BH1750_OK) {
        printf("Illuminance: %.1f lx\n", illuminance_lx);
    }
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

    // The first DHT11 reading is due immediately: the five seconds above are more
    // than the second of warm-up the sensor asks for.
    absolute_time_t dht11_due = get_absolute_time();

    while (true) {
        // Started before the DS18B20 is waited out, so the DHT11's 25 ms and the
        // BH1750's 120 ms of measuring are hidden inside its 750 ms of converting.
        bool dht11_started = dht11_ok && time_reached(dht11_due);
        if (dht11_started) {
            dht11_start_measurement();
            dht11_due = make_timeout_time_ms(DHT11_SAMPLE_PERIOD_MS);
        }
        bh1750_start_measurement();

        ds18b20_status_t status = bus_ok ? ds18b20_start_conversion() : DS18B20_NO_SENSOR;
        float temperature = 0.0f;

        if (status == DS18B20_OK) {
            // A 12-bit conversion takes up to 750 ms; the bus is idle meanwhile.
            idle_ms(DS18B20_CONVERT_MS);
            status = ds18b20_read_temperature(&temperature);
        }

        report(status, temperature);
        if (status == DS18B20_OK) {
            blink_leds();
        }

        if (dht11_started) {
            dht11_reading_t reading;
            report_dht11(dht11_read(&reading), &reading);
        }

        float illuminance = 0.0f;
        report_bh1750(bh1750_read(&illuminance), illuminance);

        idle_ms(SAMPLE_PERIOD_MS);
    }

    return 0;
}
