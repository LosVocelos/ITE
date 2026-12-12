#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------

// The network names and passwords are not here: they live in wifi_credentials.h,
// which is gitignored. Start from wifi_credentials.example.h.

// CYW43_AUTH_WPA2_AES_PSK for plain WPA2, CYW43_AUTH_WPA2_MIXED_PSK for routers
// advertising WPA2/WPA3 in mixed mode. An open or WPA3-only network starts here.
#define WIFI_AUTH               CYW43_AUTH_WPA2_AES_PSK
#define WIFI_CONNECT_TIMEOUT_MS 15000
#define WIFI_SCAN_ATTEMPTS      3
#define WIFI_RETRY_DELAY_MS     1000

// How long the first message waits for the clock before going out without a timestamp.
// SNTP adds a random delay of up to five seconds of its own, so above that comfortably.
#define NTP_FIRST_SYNC_WAIT_MS 10000

// ---------------------------------------------------------------------------
// MQTT
// ---------------------------------------------------------------------------

// Dotted decimal only - the address is parsed by hand, so no name resolution. The
// broker's login is in wifi_credentials.h.
#define MQTT_BROKER_ADDRESS "147.228.124.47"
#define MQTT_BROKER_PORT    1883
#define MQTT_TOPIC          "ite26/" TEAM_NAME

// How long the broker may hear nothing before dropping the session; the client pings
// inside it.
#define MQTT_KEEP_ALIVE_S 60

// ---------------------------------------------------------------------------
// Pins
// ---------------------------------------------------------------------------

// LED_PIN is the external LED; the Pico 2 W's own hangs off the CYW43 chip and is driven
// with cyw43_arch_gpio_put(). GP26/GP27 are the I2C1 pair, which is why the BH1750 is on
// i2c1 and not i2c0.
#define LED_PIN          21
#define DS18B20_PIN      28
#define DHT11_PIN        22
#define BH1750_I2C       i2c1
#define BH1750_SDA_PIN   26
#define BH1750_SCL_PIN   27
#define BH1750_I2C_ADDRESS 0x23      // 0x5C if ADDR goes to VCC instead of GND

// ---------------------------------------------------------------------------
// Sampling and reporting
// ---------------------------------------------------------------------------

// Reject a reading when the scratchpad CRC does not match: 7 extra 1-Wire slots per
// sample for catching bit errors on a noisy bus.
#define DS18B20_CHECK_CRC 1

// Copied into the message verbatim, so keep it free of quotes and backslashes.
#define TEAM_NAME "blue"

// The period is wall-clock time between two messages: a round's own ~0.8 s comes off the
// wait rather than being added to it, so 60000 is sixty seconds and not sixty plus change.
// It has to stay above the DS18B20's conversion and the DHT11's one-second minimum.
#define REPORT_PERIOD_MS 60000

#endif /* APP_CONFIG_H */
