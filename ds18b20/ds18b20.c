#include "ds18b20.h"

#include <stdio.h>

// One-Wire commands, sent with Skip ROM because there is only one sensor.
#define CMD_SKIP_ROM         0xCC
#define CMD_CONVERT_T        0x44
#define CMD_READ_SCRATCHPAD  0xBE

// Two temperature register values that are not measurements: +85 degC is what
// the scratchpad holds after power-up until the first conversion finishes, and
// -85 degC is the supply-fault indication.
#define TEMP_NOT_READY     0x0550             // +85.00 degC
#define TEMP_SUPPLY_FAULT  (int16_t)0xFAB0    // -85.00 degC

#define SCRATCHPAD_SIZE 9             // 8 payload bytes + CRC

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

bool ds18b20_start_conversion(void) {
    if (!onewire_reset()) {
        return false;
    }
    onewire_write_byte(CMD_SKIP_ROM);
    onewire_write_byte(CMD_CONVERT_T);
    return true;
}

bool ds18b20_read_temperature(float *temperature_c) {
    if (!onewire_reset()) {
        return false;
    }

    onewire_write_byte(CMD_SKIP_ROM);
    onewire_write_byte(CMD_READ_SCRATCHPAD);

    uint8_t scratchpad[SCRATCHPAD_SIZE];
    for (size_t i = 0; i < SCRATCHPAD_SIZE; i++) {
        scratchpad[i] = onewire_read_byte();
    }

    onewire_reset();    // end the read early and hand the bus back

#if DS18B20_CHECK_CRC
    uint8_t expected = crc8(scratchpad, SCRATCHPAD_SIZE - 1);
    if (expected != scratchpad[SCRATCHPAD_SIZE - 1]) {
        printf("[DS18B20] Scratchpad CRC mismatch: expected %02X, got %02X\n",
               expected, scratchpad[SCRATCHPAD_SIZE - 1]);
        return false;
    }
#endif

    // Temperature is a signed 12-bit value in the two payload bytes, LSB first.
    int16_t raw = (int16_t)(((uint16_t)scratchpad[1] << 8) | scratchpad[0]);
    if (raw == TEMP_NOT_READY || raw == TEMP_SUPPLY_FAULT) {
        return false;
    }

    *temperature_c = (float)raw / 16.0f;
    return true;
}
