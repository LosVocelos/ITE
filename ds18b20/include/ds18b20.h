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
//
// Both return false when the sensor does not answer the reset pulse (or, for
// the read, when the scratchpad CRC does not match).

// 12-bit resolution needs 750 ms; lower resolutions are faster.
#define DS18B20_CONVERT_MS 750

// Must be called once before the first conversion. Same meaning as
// onewire_init().
bool ds18b20_init(void);

bool ds18b20_start_conversion(void);
bool ds18b20_read_temperature(float *temperature_c);

#endif /* DS18B20_H */
