// BH1750FVI ambient light sensor over I2C.
//
// Commands only, no register addresses: write one byte to tell the chip what to
// do, read two to take its result. Written from the datasheet
// (https://www.rohm.com/datasheet/BH1750FVI/bh1750fvi-e); the MicroPython driver
// at https://github.com/flrrth/pico-bh1750 was read for orientation, but it is
// GPL-3.0, so nothing from it is copied here.
//
// This chip is asked for one conversion at a time (One-shot H-resolution mode)
// rather than put into a continuous mode. That is not preference: the continuous
// command on the module in front of me was acknowledged and then produced exactly
// one result, the same value repeating until the next reset, while the one-shot
// command gave a fresh number every time it was sent. One-shot per reading also
// means the register cannot silently go stale if a read is skipped, and it is the
// mode the datasheet gives the lowest average current for.

#include <stdio.h>

#include "bh1750.h"

#include "hardware/gpio.h"
#include "pico/time.h"

// The BH1750 speaks Fast mode too, but nothing here needs the speed - two bytes
// once per second - and 100 kHz is the one that still reads correctly when the
// only pull-ups on the bus are the Pico's internal ~50k ones. Raise it once real
// 4.7k pull-ups are on the bus.
#define I2C_BAUDRATE_HZ 100000u

#define CMD_POWER_ON       0x01
#define CMD_ONE_SHOT_H_RES 0x20    // one 1 lx resolution conversion, then power down
#define CMD_CONT_H_RES     0x30    // unused; the probe checks whether it works

// The datasheet's tTPON is 10 ms from Power on until the chip will listen again;
// twice that costs nothing and is not on the edge of a timing diagram. The chip
// powers itself down at the end of a one-shot conversion, so every measurement
// starts by waking it up again and paying that.
#define POWER_ON_SETTLE_MS 20

// How long a conversion takes, with room: the datasheet says 120 ms at the
// measurement time this driver leaves the chip configured with.
#define CONVERSION_MS 150

// Every transfer is bounded, because the plain i2c_*_blocking() variants have no
// timeout at all (their last argument is nostop) and would let a held-low bus
// stop the main loop for good. Two bytes take a little over 200 us, but the
// number has to stay well above the 120 ms a conversion takes: asked in the
// middle of one, the sensor holds the clock low until it is done, and waiting
// that out is the correct answer, not an error. Only a line that stays low
// forever uses the whole budget.
#define I2C_TIMEOUT_MS 250

// How many bytes the result register is read as.
#define RESULT_BYTES 2

// The datasheet's conversion is lux = raw / 1.2 at a measurement time of 69,
// which is what the chip comes up with and what this driver leaves it at: the two
// commands that would write it were dropped, and the first conversion this module
// ever produced came from a sequence that did not send them. Any other measurement
// time makes the divisor 1.2 * (69 / measurement_time).
#define RAW_PER_LUX 1.2f

static i2c_inst_t *s_i2c;
static uint8_t s_address;
static bool s_claimed;
static bool s_pending;               // a conversion is running or uncollected
static absolute_time_t s_ready_at;   // when its result is in the register

#ifdef BH1750_PROBE
static void probe_startup(void);
#endif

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

// The result register, big endian. Returns the transfer as a whole: the number of
// bytes read, PICO_ERROR_TIMEOUT on a bus held low, PICO_ERROR_GENERIC on a NACK.
static int read_raw(uint16_t *counts) {
    uint8_t raw[RESULT_BYTES];
    int got = i2c_read_blocking_until(s_i2c, s_address, raw, sizeof(raw), false,
                                      make_timeout_time_ms(I2C_TIMEOUT_MS));

    if (got == (int)sizeof(raw)) {
        *counts = (uint16_t)((raw[0] << 8) | raw[1]);
    }
    return got;
}

// Wake the chip, wait out its settle time, ask for one conversion. Whether the
// sensor is there is answered by this and by nothing else, so a NACK here is what
// makes an unplugged module visible again.
static bool arm_one_shot(void) {
    if (write_command(CMD_POWER_ON) != 1) {
        return false;
    }
    busy_wait_ms(POWER_ON_SETTLE_MS);

    return write_command(CMD_ONE_SHOT_H_RES) == 1;
}

void bh1750_init(i2c_inst_t *i2c, uint sda, uint scl, uint8_t address) {
#ifdef BH1750_PROBE
    // The one moment gpio_get() says something about the bus: afterwards the pads
    // belong to the I2C block. Both lines have to sit high on their own; a line
    // that does not is shorted or held down, and no command sequence reads
    // through that.
    gpio_init(sda);
    gpio_pull_up(sda);
    gpio_init(scl);
    gpio_pull_up(scl);
    printf("[BH1750 probe] idle lines SDA=%d SCL=%d, want 1 1\n",
           gpio_get(sda), gpio_get(scl));
#endif

    i2c_init(i2c, I2C_BAUDRATE_HZ);

    // GP26/GP27 are the I2C1 pair; the function select is per pin, so these two
    // lines are what decides which bus this is, not the i2c_inst_t.
    gpio_set_function(sda, GPIO_FUNC_I2C);
    gpio_set_function(scl, GPIO_FUNC_I2C);
    // Modules carry proper 4.7k..10k pull-ups; the internal ~50k ones are a spare
    // for a bare sensor on short wires and are not enough for a long cable.
    gpio_pull_up(sda);
    gpio_pull_up(scl);

    s_i2c = i2c;
    s_address = address;
    s_claimed = true;
    s_pending = false;

    // Not an error if this fails; every read reports it from then on, which is
    // also what lets a module plugged in later be noticed.
    if (write_command(CMD_POWER_ON) != 1) {
        printf("[BH1750 Info] No sensor at address 0x%02X yet\n", address);
    }

#ifdef BH1750_PROBE
    probe_startup();
#endif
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

    // Asked and not yet answered: wait out the rest of the conversion rather than
    // read the previous result back. Asked nothing at all - which is what happens
    // when the sensor was missing at the start, and what would happen if a caller
    // forgot the start exists - do the whole measurement here, slowly.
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
        // PICO_ERROR_GENERIC covers a NACK; anything short is the same story, most
        // likely a module pulled away between the two halves of a measurement.
        return BH1750_NO_SENSOR;
    }

    // Two values mean "no measurement" rather than a reading: 0x0000 is what the
    // register holds after Power on and after a Reset until a conversion replaces
    // it, and 0xFFFF is the top of the range. Nothing indoors is 54612 lx bright,
    // and the darkest real answer at this resolution is above zero, which is what
    // lets both be reported instead of believed - at the price of a covered sensor
    // reporting no measurement too.

#ifdef BH1750_PROBE
    // cmake -DBH1750_PROBE=1. Kept out of normal builds, which report readings,
    // not registers.
    static absolute_time_t s_probe_due;
    if (time_reached(s_probe_due)) {
        s_probe_due = make_timeout_time_ms(1000);
        printf("[BH1750 probe] %lu ms after boot: register 0x%04X (raw /1.2 = %.1f lx)\n",
               (unsigned long)to_ms_since_boot(get_absolute_time()), counts,
               (float)counts / RAW_PER_LUX);
    }
#endif

    if (counts == 0x0000u || counts == 0xFFFFu) {
        return BH1750_NO_MEASUREMENT;
    }

    *illuminance_lx = (float)counts / RAW_PER_LUX;
    return BH1750_OK;
}

#ifdef BH1750_PROBE
// Two commands the driver does not use, tried once at boot so the story above can
// be re-checked on the next module that misbehaves.
#define CMD_RESET 0x07

static void probe_step(const char *what, uint8_t command, uint32_t wait_ms) {
    uint16_t counts = 0;

    if (write_command(command) != 1) {
        printf("[BH1750 probe] %-22s 0x%02X not acknowledged\n", what, command);
        return;
    }
    busy_wait_ms(wait_ms);

    if (read_raw(&counts) == RESULT_BYTES) {
        printf("[BH1750 probe] %-22s register 0x%04X\n", what, counts);
    } else {
        printf("[BH1750 probe] %-22s the read did not finish\n", what);
    }
}

// Reset first, because the value it leaves behind is the one piece of evidence
// that commands reach the chip at all rather than only its ACK bit.
static void probe_startup(void) {
    busy_wait_ms(POWER_ON_SETTLE_MS);   // for the Power on init has just written
    probe_step("after Reset", CMD_RESET, 200);
    probe_step("after continuous H-res", CMD_CONT_H_RES, 1000);

    printf("[BH1750 probe] two identical values here is the continuous mode not"
           " converting; the driver asks for one-shot measurements instead\n");
}
#endif
