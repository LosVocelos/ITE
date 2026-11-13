#ifndef DS18B20_H
#define DS18B20_H

#include <stdbool.h>

#include "app_config.h"
#include "onewire.h"

// One DS18B20 (or several, all read together via Skip ROM) on DS18B20_PIN.
//
// Reading is split in two so the caller can do useful work - polling the
// Wi-Fi stack, for instance - while the sensor converts:
//
//   ds18b20_start_conversion();
//   ... wait at least DS18B20_CONVERT_MS ...
//   ds18b20_read_temperature(&t);

typedef enum {
    DS18B20_OK = 0,

    // The line never came back low after the reset pulse. With the pull-up
    // sitting on the sensor cable end, this is what an unplugged or unpowered
    // sensor looks like.
    DS18B20_NO_SENSOR,

    // The sensor answered the reset but the scratchpad CRC did not match:
    // the wiring is intact, the signal is not clean.
    DS18B20_CRC_ERROR,

    // The sensor answered and its CRC is fine, but it is reporting the
    // power-on value or a supply fault rather than a temperature.
    DS18B20_NO_MEASUREMENT,
} ds18b20_status_t;

// Human-readable meaning of a status, for logging.
const char *ds18b20_status_text(ds18b20_status_t status);

// 12-bit resolution needs 750 ms; lower resolutions are faster.
#define DS18B20_CONVERT_MS 750

// Must be called once before the first conversion. Same meaning as
// onewire_init().
bool ds18b20_init(void);

ds18b20_status_t ds18b20_start_conversion(void);
ds18b20_status_t ds18b20_read_temperature(float *temperature_c);

#endif /* DS18B20_H */
