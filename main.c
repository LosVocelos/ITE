#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/ip4_addr.h" // Added for ip4addr_ntoa()

// Put your Wi-Fi credentials here if you want to test the connection!
const char WIFI_SSID[] = "***REMOVED***";
const char WIFI_PASSWORD[] = "***REMOVED***";
const int LED_PIN = 15;

int main() {
    // Initialize standard I/O
    stdio_init_all();

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);

    sleep_ms(2000); // Give the serial console a moment to connect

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

    // 4. BLINK THE LED
    while (true) {
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1); // LED ON
        gpio_put(LED_PIN, true);
        sleep_ms(500);

        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0); // LED OFF
        gpio_put(LED_PIN, false);
        sleep_ms(500);
    }
}
