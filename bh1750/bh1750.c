// BH1750FVI ambient light sensor over I2C: commands only, no register addresses -
// write one byte to ask, read two to take the result. Written from the datasheet
// (https://www.rohm.com/datasheet/BH1750FVI/bh1750fvi-e); the GPL-3.0 MicroPython
// driver at https://github.com/flrrth/pico-bh1750 was read for orientation only.
//
// One conversion is asked for per reading (one-shot H-resolution mode) rather than the
// chip being left in a continuous mode: the continuous command on this module was
// acknowledged and then produced exactly one result, repeating it until reset, while
// one-shot gave a fresh number every time.

#include <stdio.h>

#include "bh1750.h"

#include "hardware/gpio.h"
#include "pico/time.h"

// Nothing here needs speed - two bytes once a period - and 100 kHz still reads
// correctly on the Pico's internal pull-ups alone. Raise it with real 4.7k ones.
#define I2C_BAUDRATE_HZ 100000u

#define CMD_POWER_ON       0x01
#define CMD_ONE_SHOT_H_RES 0x20    // one conversion, then the chip powers itself down

// Datasheet tTPON is 10 ms; doubled, because the chip powers down after every one-shot
// conversion and so pays this at the start of each measurement.
#define POWER_ON_SETTLE_MS 20

// Datasheet says 120 ms for a conversion, with room.
#define CONVERSION_MS 150

// Every transfer is bounded: the plain i2c_*_blocking() calls have no timeout (their
// last argument is nostop) and a bus held low would stop the main loop for good. Asked
// during a conversion the sensor holds the clock low, and waiting that out is correct,
// so this stays above CONVERSION_MS; only a line held low forever uses all of it.
#define I2C_TIMEOUT_MS 250

#define RESULT_BYTES 2

// lux = raw / 1.2, valid at the measurement time of 69 the chip comes up with and this
// driver leaves alone. Another measurement time makes it 1.2 * (69 / measurement_time).
#define RAW_PER_LUX 1.2f

static i2c_inst_t *s_i2c;
static uint8_t s_address;
static bool s_claimed;
static bool s_pending;               // a conversion is running or uncollected
static absolute_time_t s_ready_at;   // when its result is in the register

const char *bh1750_status_text(bh1750_status_t status) {
    switch (status) {
        case BH1750_NO_SENSOR:
            return "address not acknowledged - sensor unplugged or unpowered?";
        case BH1750_BUS_ERROR:
            return "I2C transfer did not finish (bus stuck low?)";
        case BH1750_NO_MEASUREMENT:
            return "result register holds no measurement";
        case BH1750_OK:
        default:
            return "ok";
    }
}

static int write_command(uint8_t command) {
    return i2c_write_blocking_until(s_i2c, s_address, &command, 1, false,
                                    make_timeout_time_ms(I2C_TIMEOUT_MS));
}

// The result register, big endian. Returns the transfer as a whole: bytes read,
// PICO_ERROR_TIMEOUT on a bus held low, PICO_ERROR_GENERIC on a NACK.
static int read_raw(uint16_t *counts) {
    uint8_t raw[RESULT_BYTES];
    int got = i2c_read_blocking_until(s_i2c, s_address, raw, sizeof(raw), false,
                                      make_timeout_time_ms(I2C_TIMEOUT_MS));

    if (got == (int)sizeof(raw)) {
        *counts = (uint16_t)((raw[0] << 8) | raw[1]);
    }
    return got;
}

// Wake the chip, wait out its settle time, ask for one conversion. Whether the sensor is
// there is answered here and nowhere else.
static bool arm_one_shot(void) {
    if (write_command(CMD_POWER_ON) != 1) {
        return false;
    }
    busy_wait_ms(POWER_ON_SETTLE_MS);

    return write_command(CMD_ONE_SHOT_H_RES) == 1;
}

void bh1750_init(i2c_inst_t *i2c, uint sda, uint scl, uint8_t address) {
    i2c_init(i2c, I2C_BAUDRATE_HZ);

    // Which bus this is decided by these two pins, not by the i2c_inst_t: GP26/GP27 are
    // the I2C1 pair.
    gpio_set_function(sda, GPIO_FUNC_I2C);
    gpio_set_function(scl, GPIO_FUNC_I2C);
    gpio_pull_up(sda);
    gpio_pull_up(scl);

    s_i2c = i2c;
    s_address = address;
    s_claimed = true;
    s_pending = false;

    // Not an error if this fails; every read reports it from then on, which is also what
    // lets a module plugged in later be noticed.
    if (write_command(CMD_POWER_ON) != 1) {
        printf("[BH1750 Info] No sensor at address 0x%02X yet\n", address);
    }
}

void bh1750_start_measurement(void) {
    if (!s_claimed) {
        return;
    }

    s_pending = arm_one_shot();
    if (s_pending) {
        s_ready_at = make_timeout_time_ms(CONVERSION_MS);
    }
}

bh1750_status_t bh1750_read(float *illuminance_lx) {
    if (!s_claimed) {
        return BH1750_BUS_ERROR;
    }

    // Asked and not yet answered: wait out the conversion rather than read the previous
    // result back. Asked nothing at all - sensor missing at the start, or a caller that
    // forgot the start exists: do the whole measurement here, slowly.
    if (!s_pending) {
        if (!arm_one_shot()) {
            return BH1750_NO_SENSOR;
        }
        busy_wait_ms(CONVERSION_MS);
    } else {
        int64_t left_us = absolute_time_diff_us(get_absolute_time(), s_ready_at);
        if (left_us > 0) {
            busy_wait_us_32((uint32_t)left_us);
        }
    }
    s_pending = false;

    uint16_t counts;
    int got = read_raw(&counts);

    if (got == PICO_ERROR_TIMEOUT) {
        return BH1750_BUS_ERROR;
    }
    if (got != RESULT_BYTES) {
        // PICO_ERROR_GENERIC covers a NACK; short reads tell the same story.
        return BH1750_NO_SENSOR;
    }

    // Two values mean "no measurement" rather than a reading: 0x0000 is what the register
    // holds from Power on until a conversion replaces it, 0xFFFF is the top of the range.
    // Nothing indoors is 54612 lx bright and no real dark reading is exactly zero, which
    // is what lets both be reported instead of believed - at the price of a covered
    // sensor reporting no measurement too.
    if (counts == 0x0000u || counts == 0xFFFFu) {
        return BH1750_NO_MEASUREMENT;
    }

    *illuminance_lx = (float)counts / RAW_PER_LUX;
    return BH1750_OK;
}
