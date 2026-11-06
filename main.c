// Pico 2 W: reads a DS18B20 temperature sensor and reports it over the USB
// serial console, while keeping a Wi-Fi connection up.
//
// Layout:
//   app_config.h     pins, credentials, timing knobs
//   onewire.[h,c]    1-Wire bus driver (PIO or bit-bang, see CMakeLists.txt)
//   ds18b20.[h,c]    sensor commands, scratchpad, CRC
//   wifi.[h,c]       CYW43 bring-up and association
//   main.c           the loop below

#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/time.h"

#include "app_config.h"
#include "ds18b20.h"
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

int main(void) {
    stdio_init_all();

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    sleep_ms(5000);
    printf("Initializing...\n");

    // A dead network is not a reason to stop measuring temperatures, so the
    // result is only reported, not acted upon.
    wifi_connect();

    bool sensor_present = ds18b20_init();
    if (sensor_present) {
        printf("DS18B20 Temperature Sensor Initialized on GPIO %d\n", DS18B20_PIN);
    } else {
        printf("No DS18B20 on GPIO %d, will keep retrying\n", DS18B20_PIN);
    }

    while (true) {
        if (!sensor_present || !ds18b20_start_conversion()) {
            printf("Sensor not responding. Retrying...\n");
            idle_ms(SAMPLE_PERIOD_MS);
            continue;
        }

        // A 12-bit conversion takes up to 750 ms; the bus is idle meanwhile.
        idle_ms(DS18B20_CONVERT_MS);

        float temperature = 0.0f;
        if (ds18b20_read_temperature(&temperature)) {
            printf("Temperature: %.2f °C  (%.2f °F)\n",
                   temperature, (temperature * 9.0f / 5.0f) + 32.0f);
            blink_leds();
        } else {
            printf("Sensor not responding. Retrying...\n");
        }

        idle_ms(SAMPLE_PERIOD_MS);
    }

    return 0;
}
