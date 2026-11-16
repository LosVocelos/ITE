#ifndef APP_CONFIG_H
#define APP_CONFIG_H

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------

// The network names and their passwords are deliberately not here: they live in
// wifi_credentials.h, which is gitignored. Start from wifi_credentials.example.h.

// CYW43_AUTH_WPA2_AES_PSK for plain WPA2, CYW43_AUTH_WPA2_MIXED_PSK for
// routers advertising WPA2/WPA3 in mixed mode.
#define WIFI_AUTH               CYW43_AUTH_WPA2_AES_PSK
#define WIFI_CONNECT_TIMEOUT_MS 15000

// How often the scan that looks for the wanted networks is run before the
// firmware gives up on the network and carries on with the sensors.
#define WIFI_SCAN_ATTEMPTS  3
#define WIFI_RETRY_DELAY_MS 1000

// How long the first message waits for the clock to be set before going out without
// a timestamp. The SNTP client starts with a random delay of up to five seconds of
// its own, so this has to be comfortably above that.
#define NTP_FIRST_SYNC_WAIT_MS 10000

// ---------------------------------------------------------------------------
// MQTT
// ---------------------------------------------------------------------------

// Dotted-decimal only: the address is parsed by hand, so no name resolution is
// involved. The broker's login is in wifi_credentials.h.
#define MQTT_BROKER_ADDRESS "147.228.124.47"
#define MQTT_BROKER_PORT    1883

// One topic for everything this board reports, team name from below.
#define MQTT_TOPIC "ite26/" TEAM_NAME

// How long the broker may hear nothing from us before it drops the session. The
// client sends its own pings inside that, see mqtt/mqtt_out.c.
#define MQTT_KEEP_ALIVE_S 60

// ---------------------------------------------------------------------------
// Pins
// ---------------------------------------------------------------------------

// External LED wired to this GPIO (the Pico 2 W's onboard LED hangs off the
// CYW43 chip and is driven through cyw43_arch_gpio_put()).
#define LED_PIN     21
#define DS18B20_PIN 28
#define DHT11_PIN   22

// BH1750 ambient light sensor. GP26 and GP27 are the I2C1 data and clock pair,
// which is why this one is on i2c1 and not on i2c0.
#define BH1750_I2C         i2c1
#define BH1750_SDA_PIN     26
#define BH1750_SCL_PIN     27
#define BH1750_I2C_ADDRESS 0x23    // 0x5C if the ADDR pin goes to VCC instead of GND

// ---------------------------------------------------------------------------
// Sampling and reporting
// ---------------------------------------------------------------------------

// Reject a reading when the scratchpad CRC does not match. Costs 7 extra
// 1-Wire slots per sample, but catches bit errors on a noisy bus.
#define DS18B20_CHECK_CRC 1

// Copied into the message verbatim, so keep it free of quotes and backslashes.
#define TEAM_NAME "blue"

// One round of measuring and one message per period. The sensors are asked once per
// period rather than continuously, which is what leaves the rest of the period free
// for waiting; a round costs the DS18B20's 750 ms, because all three are started
// together and the slowest one sets the pace.
//
// The period is wall-clock time between two messages: the round's own ~0.8 s is taken
// off the wait rather than added to it, so 60000 is sixty seconds and not sixty plus
// change. It has to stay above a second, for the DS18B20's conversion, and above the
// DHT11's own one-second minimum between readings.
#define REPORT_PERIOD_MS 60000

#endif /* APP_CONFIG_H */
