#include "app_config.h"
#include "ds18b20.h"
#include "onewire.h"

// One-Wire commands, sent with Skip ROM because there is only one sensor.
#define CMD_SKIP_ROM         0xCC
#define CMD_CONVERT_T        0x44
#define CMD_READ_SCRATCHPAD  0xBE

// Two temperature register values that are not measurements: +85 degC is what
// the scratchpad holds after power-up until the first conversion finishes, and
// -85 degC is the supply-fault indication.
#define TEMP_NOT_READY     0x0550             // +85.00 degC
#define TEMP_SUPPLY_FAULT  (int16_t)0xFAB0    // -85.00 degC

#define SCRATCHPAD_SIZE 9                     // 8 payload bytes + CRC

bool ds18b20_init(void) {
    return onewire_init(DS18B20_PIN);
}

// Maxim/Dallas CRC-8, polynomial x^8 + x^5 + x^4 + 1, LSB first.
static uint8_t crc8(const uint8_t *data, size_t len) {
    uint8_t crc = 0;
    while (len--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x01u) ? (uint8_t)((crc >> 1) ^ 0x8Cu) : (uint8_t)(crc >> 1);
        }
    }
    return crc;
}

const char *ds18b20_status_text(ds18b20_status_t status) {
    switch (status) {
        case DS18B20_NO_SENSOR:
            return "no presence pulse - sensor unplugged or unpowered?";
        case DS18B20_CRC_ERROR:
            return "scratchpad CRC mismatch - signal too noisy to trust";
        case DS18B20_NO_MEASUREMENT:
            return "sensor reports no measurement (supply or conversion issue)";
        case DS18B20_OK:
        default:
            return "ok";
    }
}

ds18b20_status_t ds18b20_start_conversion(void) {
    if (!onewire_reset()) {
        return DS18B20_NO_SENSOR;
    }

    onewire_write_byte(CMD_SKIP_ROM);
    onewire_write_byte(CMD_CONVERT_T);
    return DS18B20_OK;
}

ds18b20_status_t ds18b20_read_temperature(float *temperature_c) {
    uint8_t scratchpad[SCRATCHPAD_SIZE];

    if (!onewire_reset()) {
        return DS18B20_NO_SENSOR;
    }

    onewire_write_byte(CMD_SKIP_ROM);
    onewire_write_byte(CMD_READ_SCRATCHPAD);
    onewire_read_bytes(scratchpad, SCRATCHPAD_SIZE);

    onewire_reset();    // end the read early and hand the bus back

#if DS18B20_CHECK_CRC
    if (crc8(scratchpad, SCRATCHPAD_SIZE - 1) != scratchpad[SCRATCHPAD_SIZE - 1]) {
        return DS18B20_CRC_ERROR;
    }
#endif

    // Temperature is a signed 12-bit value in the two payload bytes, LSB first.
    int16_t raw = (int16_t)(((uint16_t)scratchpad[1] << 8) | scratchpad[0]);
    if (raw == TEMP_NOT_READY || raw == TEMP_SUPPLY_FAULT) {
        return DS18B20_NO_MEASUREMENT;
    }

    *temperature_c = (float)raw / 16.0f;
    return DS18B20_OK;
}
