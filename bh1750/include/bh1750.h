#ifndef BH1750_H
#define BH1750_H

#include <stdbool.h>
#include <stdint.h>

#include "hardware/i2c.h"
#include "pico/types.h"      // uint

// ROHM BH1750FVI digital ambient light sensor on an I2C bus.
//
// The chip has no registers to talk to, only single-byte commands. One of them
// asks for a single conversion, which takes 120 ms and ends with the chip going
// back to sleep, so this driver has the same start/collect shape as the DS18B20
// and the DHT11: bh1750_start_measurement() asks for one and bh1750_read() picks
// it up afterwards. main.c does that around the DS18B20's own conversion wait, so
// the 120 ms costs the loop no time at all.
//
// The chip also has continuous modes, which would need no scheduling at all; see
// the note at the top of bh1750.c for why this one is not driven that way.
//
// Nothing here is timed by hand either - the I2C peripheral and the sensor clock
// the exchange together, and both are happy to wait for each other - so there is
// no PIO program in this folder and the Wi-Fi driver cannot disturb it.
//
// Both bus lines need a pull-up to 3.3 V. GY-302 style modules carry them; a
// bare BH1750 on a breadboard does not. The ADDR pin picks the address: GND
// gives 0x23, VCC gives 0x5C.

typedef enum {
    BH1750_OK = 0,

    // The address was not acknowledged: an unpowered sensor, the wrong address,
    // or a wire that is not in. The next start or read introduces itself again,
    // so plugging the sensor back in recovers without a reset.
    BH1750_NO_SENSOR,

    // The transfer started and did not finish, or nothing was ever initialised.
    // A bus stuck low looks like this; unplugging the sensor usually frees it.
    BH1750_BUS_ERROR,

    // The result register holds 0x0000 or 0xFFFF: what the chip leaves there
    // before its first conversion, rather than a measurement. A sensor in real
    // darkness reports the same, the two not being distinguishable.
    BH1750_NO_MEASUREMENT,
} bh1750_status_t;

// Human-readable meaning of a status, for logging.
const char *bh1750_status_text(bh1750_status_t status);

// Brings the bus up at 100 kHz and checks that something answers the address.
// Nothing to fail here: an absent sensor is reported by every subsequent read
// instead, which is also what lets it appear later.
//
// Only call this once per bus - a second sensor on the same pins wants the bus
// bring-up moved into a folder of its own rather than run twice.
void bh1750_init(i2c_inst_t *i2c, uint sda, uint scl, uint8_t address);

// Asks for one conversion. Blocks for the 20 ms the chip takes to wake up; the
// 120 ms of converting after that are on its own time, so call this before
// something the loop was going to wait out anyway.
void bh1750_start_measurement(void);

// The conversion the last start asked for, in lux: 1..54612.
//
// Waits for it if it has not finished, and measures on the spot if nobody started
// one, so a caller that skips the start gets a slow read rather than the previous
// reading again.
bh1750_status_t bh1750_read(float *illuminance_lx);

#endif /* BH1750_H */
