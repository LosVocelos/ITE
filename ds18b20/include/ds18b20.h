#ifndef DS18B20_H
#define DS18B20_H

#include <stdbool.h>

#include "app_config.h"
#include "onewire.h"

// One DS18B20 (or several read together via Skip ROM) on DS18B20_PIN. Reading is split
// in two so the caller can do something useful while the sensor converts:
//
//   ds18b20_start_conversion();
//   ... at least DS18B20_CONVERT_MS of something else ...
//   ds18b20_read(&t);

typedef enum {
    DS18B20_OK = 0,

    // No presence pulse after the reset: unplugged or unpowered.
    DS18B20_NO_SENSOR,

    // It answered, but the scratchpad CRC did not match: wiring intact, signal noisy.
    DS18B20_CRC_ERROR,

    // Answered and CRC fine, but reporting the power-on value or a supply fault.
    DS18B20_NO_MEASUREMENT,
} ds18b20_status_t;

const char *ds18b20_status_text(ds18b20_status_t status);

// 12-bit resolution needs 750 ms; lower resolutions are faster.
#define DS18B20_CONVERT_MS 750

bool ds18b20_init(void);

ds18b20_status_t ds18b20_start_conversion(void);
ds18b20_status_t ds18b20_read(float *temperature_c);

#endif /* DS18B20_H */
