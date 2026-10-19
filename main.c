#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/sync.h"

#define LED_PIN 15
#define DS18B20_PIN 16

// Put your Wi-Fi credentials here if you want to test the connection!
const char WIFI_SSID[] = "***REMOVED***";
const char WIFI_PASSWORD[] = "***REMOVED***";

// ---------------------------------------------------------------------------
// Low-Level 1-Wire Driver (Using busy_wait_us)
// ---------------------------------------------------------------------------

void onewire_init(uint gpio) {
    gpio_init(gpio);
    gpio_put(gpio, 0);          // Prime output buffer with 0
    gpio_set_dir(gpio, GPIO_IN); // High-Z mode (line pulled HIGH by resistor)
    gpio_pull_up(gpio);          // Enable internal pull-up as backup
}

static inline void onewire_drive_low(uint gpio) {
    gpio_set_dir(gpio, GPIO_OUT);
}

static inline void onewire_release(uint gpio) {
    gpio_set_dir(gpio, GPIO_IN);
}

// Reset pulse: returns true if sensor responds with a presence pulse
bool onewire_reset(uint gpio) {
    // Quick check: line must be HIGH before starting
    onewire_release(gpio);
    busy_wait_us(10);
    if (!gpio_get(gpio)) {
        printf("[1-Wire Error] Pin %d is stuck LOW! (Check wiring/resistor)\n", gpio);
        return false;
    }

    onewire_drive_low(gpio);
    busy_wait_us(480); // Reset pulse

    uint32_t interrupts = save_and_disable_interrupts();
    onewire_release(gpio);
    busy_wait_us(70);
    bool presence = !gpio_get(gpio); // Sensor pulls LOW if present
    restore_interrupts(interrupts);

    busy_wait_us(410); // Complete the 480us slot
    return presence;
}

void onewire_write_bit(uint gpio, bool bit) {
    uint32_t interrupts = save_and_disable_interrupts();
    if (bit) {
        onewire_drive_low(gpio);
        busy_wait_us(6);
        onewire_release(gpio);
        busy_wait_us(64);
    } else {
        onewire_drive_low(gpio);
        busy_wait_us(60);
        onewire_release(gpio);
        busy_wait_us(10);
    }
    restore_interrupts(interrupts);
}

bool onewire_read_bit(uint gpio) {
    uint32_t interrupts = save_and_disable_interrupts();
    onewire_drive_low(gpio);
    busy_wait_us(3);
    onewire_release(gpio);
    busy_wait_us(10);
    bool bit = gpio_get(gpio);
    busy_wait_us(55);
    restore_interrupts(interrupts);
    return bit;
}

void onewire_write_byte(uint gpio, uint8_t byte) {
    for (int i = 0; i < 8; i++) {
        onewire_write_bit(gpio, byte & 0x01);
        byte >>= 1;
    }
}

uint8_t onewire_read_byte(uint gpio) {
    uint8_t byte = 0;
    for (int i = 0; i < 8; i++) {
        if (onewire_read_bit(gpio)) {
            byte |= (1 << i);
        }
    }
    return byte;
}

// ---------------------------------------------------------------------------
// DS18B20 High-Level Functions
// ---------------------------------------------------------------------------

bool ds18b20_read_temp(uint gpio, float *temp_celsius) {
    // 1. Reset and tell sensor to perform temperature conversion
    if (!onewire_reset(gpio)) {
        return false;
    }

    onewire_write_byte(gpio, 0xCC); // Skip ROM (broadcast to sensor)
    onewire_write_byte(gpio, 0x44); // Convert T command

    // Wait 750ms for conversion (Interrupts are active here, so sleep_ms is safe)
    sleep_ms(750);

    // 2. Read Scratchpad
    if (!onewire_reset(gpio)) {
        return false;
    }

    onewire_write_byte(gpio, 0xCC); // Skip ROM
    onewire_write_byte(gpio, 0xBE); // Read Scratchpad command

    uint8_t lsb = onewire_read_byte(gpio);
    uint8_t msb = onewire_read_byte(gpio);

    // Reset line to terminate scratchpad read early
    onewire_reset(gpio);

    // 3. Convert raw 12-bit value to Celsius
    int16_t raw = (int16_t)((msb << 8) | lsb);
    *temp_celsius = (float)raw / 16.0f;

    return true;
}

// ---------------------------------------------------------------------------
// Main Loop
// ---------------------------------------------------------------------------

int main() {
    stdio_init_all();
    gpio_init(LED_PIN);

    gpio_set_dir(LED_PIN, GPIO_OUT);
    sleep_ms(2000);

    // Initialize the CYW43 wireless chip
    if (cyw43_arch_init() != 0) {
        printf("Failed to initialize CYW43 architecture\n");
        return -1;
    }

    // 1. ENABLE STATION MODE
    // This turns on the Wi-Fi hardware. It is REQUIRED to read the MAC address!
    cyw43_arch_enable_sta_mode();

    // 2. READ THE MAC ADDRESS
    uint8_t mac[6];

    if (cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac) == 0) {
        printf("Pico 2 W MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\n",
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        printf("Failed to read MAC address\n");
    }

    // 3. (OPTIONAL) CONNECT TO WI-FI
    printf("Connecting to Wi-Fi...\n");

    // Attempt to connect with a 10-second timeout
    // 3. Connect with MIXED authentication and a 30-second timeout
    // Using CYW43_AUTH_WPA2_MIXED_PSK ensures compatibility with both standard WPA2 and modern WPA2/WPA3 mixed routers.
    int err = cyw43_arch_wifi_connect_timeout_ms(
        WIFI_SSID,
        WIFI_PASSWORD,
        CYW43_AUTH_WPA2_AES_PSK,
        10000
    );

    if (err != 0) {
        printf("Failed to connect to Wi-Fi. Error code: %d\n", err);
    } else {
        printf("Connected successfully!\n");

        // Print IP Address, Subnet Mask, and Gateway
        printf("IP Address : %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
        printf("Netmask    : %s\n", ip4addr_ntoa(netif_ip4_netmask(netif_default)));
        printf("Gateway    : %s\n", ip4addr_ntoa(netif_ip4_gw(netif_default)));
    }

    onewire_init(DS18B20_PIN);
    printf("DS18B20 Temperature Sensor Initialized on GPIO %d\n", DS18B20_PIN);

    while (true) {
        float temperature = 0.0f;

        if (ds18b20_read_temp(DS18B20_PIN, &temperature)) {
            printf("Temperature: %.2f °C  (%.2f °F)\n",
                   temperature, (temperature * 9.0f / 5.0f) + 32.0f);

            // Blink LED on valid read
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
            gpio_put(LED_PIN, true);
            sleep_ms(100);
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            gpio_put(LED_PIN, false);
        } else {
            printf("Sensor not responding. Retrying...\n");
        }

        sleep_ms(500);
    }

    return 0;
}
