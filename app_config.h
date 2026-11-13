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
#define WIFI_CONNECT_TIMEOUT_MS 15000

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
// Sampling
// ---------------------------------------------------------------------------

#define SAMPLE_PERIOD_MS 500

// The DHT11 is much slower than the DS18B20 and must not be polled more often
// than once a second; 2 s is what its datasheet assumes. The measurement itself
// runs in the background, so this only says how often to ask.
#define DHT11_SAMPLE_PERIOD_MS 2000

// Reject a reading when the scratchpad CRC does not match. Costs 7 extra
// 1-Wire slots per sample, but catches bit errors on a noisy bus.
#define DS18B20_CHECK_CRC 1

#endif /* APP_CONFIG_H */
