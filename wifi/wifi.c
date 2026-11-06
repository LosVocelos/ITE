#include "wifi.h"

#include <stdio.h>

#include "app_config.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"

static void print_mac(void) {
    uint8_t mac[6];

    if (cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac) == 0) {
        printf("Pico 2 W MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\n",
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        printf("Failed to read MAC address\n");
    }
}

static void print_ipv4_settings(void) {
    printf("IP Address : %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
    printf("Netmask    : %s\n", ip4addr_ntoa(netif_ip4_netmask(netif_default)));
    printf("Gateway    : %s\n", ip4addr_ntoa(netif_ip4_gw(netif_default)));
}

bool wifi_connect(void) {
    if (cyw43_arch_init() != 0) {
        printf("Failed to initialize CYW43 architecture\n");
        return false;
    }

    // Station mode powers the radio up, which is also what makes the MAC
    // address readable.
    cyw43_arch_enable_sta_mode();
    print_mac();

    printf("Connecting to Wi-Fi...\n");
    int err = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD, WIFI_AUTH,
                                                 WIFI_CONNECT_TIMEOUT_MS);
    if (err != 0) {
        printf("Failed to connect to Wi-Fi. Error code: %d\n", err);
        return false;
    }

    printf("Connected successfully!\n");
    print_ipv4_settings();
    return true;
}
