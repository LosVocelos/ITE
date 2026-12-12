#ifndef BH1750_H
#define BH1750_H

#include <stdbool.h>
#include <stdint.h>

#include "hardware/i2c.h"
#include "pico/types.h"      // uint

// ROHM BH1750FVI digital ambient light sensor. Single-byte commands, no registers to
// talk to, and a conversion takes 120 ms and ends with the chip asleep - so the same
// start/collect shape as the other two sensors: bh1750_start_measurement() asks for one,
// bh1750_read() picks it up. main.c does that around the DS18B20's own conversion wait,
// so the 120 ms costs the loop no time.
//
// Both lines need a pull-up. GY-302 style modules carry them; a bare sensor does not.
// ADDR to GND gives 0x23, to VCC 0x5C.

typedef enum {
    BH1750_OK = 0,

    // Address not acknowledged. Asked again on every read, so plugging it back in
    // recovers without a reset.
    BH1750_NO_SENSOR,

    // A transfer that did not finish, or nothing initialised. A bus stuck low.
    BH1750_BUS_ERROR,

    // The register holds 0x0000 or 0xFFFF: what the chip leaves there before its first
    // conversion. A sensor in real darkness looks identical.
    BH1750_NO_MEASUREMENT,
} bh1750_status_t;

const char *bh1750_status_text(bh1750_status_t status);

// Brings the bus up at 100 kHz. Nothing to fail here: an absent sensor is reported by
// every read after this instead. Call once per bus.
void bh1750_init(i2c_inst_t *i2c, uint sda, uint scl, uint8_t address);

// Asks for one conversion. Blocks for the 20 ms the chip takes to wake up; the
// conversion itself is on its own time, so start it before something the loop waits for
// anyway.
void bh1750_start_measurement(void);

// The conversion the last start asked for, in lux: 1..54612. Waits if it has not
// finished, and measures on the spot if nobody started one, so a caller that skips the
// start gets a slow read rather than the previous reading again.
bh1750_status_t bh1750_read(float *illuminance_lx);

#endif /* BH1750_H */
