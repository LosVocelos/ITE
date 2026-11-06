#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------

// Do not commit real credentials to a public repository!
#define WIFI_SSID       "***REMOVED***"
#define WIFI_PASSWORD   "***REMOVED***"

// CYW43_AUTH_WPA2_AES_PSK for plain WPA2, CYW43_AUTH_WPA2_MIXED_PSK for
// routers advertising WPA2/WPA3 in mixed mode.
#define WIFI_AUTH               CYW43_AUTH_WPA2_AES_PSK
#define WIFI_CONNECT_TIMEOUT_MS 30000

// ---------------------------------------------------------------------------
// Pins
// ---------------------------------------------------------------------------

// External LED wired to this GPIO (the Pico 2 W's onboard LED hangs off the
// CYW43 chip and is driven through cyw43_arch_gpio_put()).
#define LED_PIN     21
#define DS18B20_PIN 28

// ---------------------------------------------------------------------------
// Sampling
// ---------------------------------------------------------------------------

#define SAMPLE_PERIOD_MS 500

// Reject a reading when the scratchpad CRC does not match. Costs 7 extra
// 1-Wire slots per sample, but catches bit errors on a noisy bus.
#define DS18B20_CHECK_CRC 1

#endif /* APP_CONFIG_H */
