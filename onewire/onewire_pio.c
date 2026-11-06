// 1-Wire backend: PIO state machine.
//
// The whole waveform (reset pulse, read slot, write slot) is produced by the
// state machine in onewire.pio, so the timings stay exact no matter what the
// CPU is doing. That matters here because the CYW43 Wi-Fi driver runs its
// SDIO transfers with interrupts disabled for tens of microseconds at a time,
// which is long enough to wreck a bit-banged 1-Wire slot.

#include <stdio.h>

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "onewire.h"
#include "onewire.pio.h"

// Slot word layout, see onewire.pio
#define SLOT_LOW(us)    (((uint32_t)(us) & 0x0FFFu) << 0)
#define SLOT_SAMPLE(us) (((uint32_t)(us) & 0x00FFu) << 12)
#define SLOT_HOLD(us)   (((uint32_t)(us) & 0x0FFFu) << 20)

// Slot timings in microseconds, from the DS18B20 datasheet.
#define T_RESET_LOW    480
#define T_RESET_SAMPLE 70   // presence pulse appears 60..240 us after release
#define T_RESET_HOLD   410

#define T_WRITE1_LOW   6
#define T_WRITE1_HOLD  64
#define T_WRITE0_LOW   60
#define T_WRITE0_HOLD  10

#define T_READ_LOW     3
#define T_READ_SAMPLE  7    // -> sample ~12 us into the slot; tRDV ends at 15 us
#define T_READ_HOLD    50   // -> ~65 us slot, above the 60 us minimum

static PIO s_pio;
static uint s_sm;
static uint s_offset;
static uint s_pin;
static bool s_claimed;

// Run one time slot; the sampled version also waits for the bit the state
// machine puts into the RX FIFO.
static inline void onewire_slot(uint32_t slot) {
    pio_sm_put_blocking(s_pio, s_sm, slot);
}

static inline bool onewire_slot_and_sample(uint32_t slot) {
    pio_sm_put_blocking(s_pio, s_sm, slot);
    return pio_sm_get_blocking(s_pio, s_sm) != 0;
}

bool onewire_init(uint pin) {
    if (s_claimed) {
        onewire_deinit();
    }

    // Set the pad up before handing the pin over to the PIO: high-impedance,
    // output latch 0, internal pull-up as a spare for the external 4.7k.
    gpio_init(pin);
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);

    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&onewire_program, &s_pio, &s_sm,
                                                          &s_offset, pin, 1, true)) {
        printf("[1-Wire Error] No free PIO state machine for pin %d\n", pin);
        return false;
    }

    // Route the pin to whichever PIO instance the claim helper picked; without
    // this the state machine would drive nothing but its own registers.
    pio_gpio_init(s_pio, pin);

    pio_sm_config c = onewire_program_get_default_config(s_offset);
    sm_config_set_out_pins(&c, pin, 1);   // direction is flipped via SET
    sm_config_set_set_pins(&c, pin, 1);   // one pin only, neighbours stay alone
    sm_config_set_in_pins(&c, pin);
    // One state machine step per microsecond. This is a snapshot of clk_sys:
    // call onewire_init() again after any change to the system clock.
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / 1000000.0f);
    // Autopull stays off: the program issues its own `pull block`, which keeps
    // the wait-for-work in the slot preamble instead of mid-slot.
    sm_config_set_out_shift(&c, true, false, 32);
    sm_config_set_in_shift(&c, true, true, 32);   // one RX word per sampled slot

    pio_sm_init(s_pio, s_sm, s_offset, &c);
    pio_sm_set_pins_with_mask(s_pio, s_sm, 0, 1u << pin);         // open-drain: latch stays 0
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, pin, 1, false);   // leave the bus idle
    pio_sm_set_enabled(s_pio, s_sm, true);

    s_pin = pin;
    s_claimed = true;

    // A healthy bus idles high.
    busy_wait_us(100);
    if (!gpio_get(pin)) {
        printf("[1-Wire Error] Pin %d is stuck LOW! (Check wiring/resistor)\n", pin);
        onewire_deinit();
        return false;
    }

    return true;
}

void onewire_deinit(void) {
    if (!s_claimed) {
        return;
    }
    pio_remove_program_and_unclaim_sm(&onewire_program, s_pio, s_sm, s_offset);
    gpio_init(s_pin);   // back to a plain, unclaimed pin
    s_claimed = false;
}

bool onewire_reset(void) {
    bool line_high = onewire_slot_and_sample(SLOT_LOW(T_RESET_LOW) |
                                              SLOT_SAMPLE(T_RESET_SAMPLE) |
                                              SLOT_HOLD(T_RESET_HOLD));
    return !line_high;    // a pulled-low line at the sample point means presence
}

void onewire_write_bit(bool bit) {
    if (bit) {
        onewire_slot(SLOT_LOW(T_WRITE1_LOW) | SLOT_HOLD(T_WRITE1_HOLD));
    } else {
        onewire_slot(SLOT_LOW(T_WRITE0_LOW) | SLOT_HOLD(T_WRITE0_HOLD));
    }
}

bool onewire_read_bit(void) {
    return onewire_slot_and_sample(SLOT_LOW(T_READ_LOW) |
                                   SLOT_SAMPLE(T_READ_SAMPLE) |
                                   SLOT_HOLD(T_READ_HOLD));
}

void onewire_write_byte(uint8_t byte) {
    for (int i = 0; i < 8; i++) {
        onewire_write_bit(byte & 0x01u);
        byte >>= 1;
    }
}

uint8_t onewire_read_byte(void) {
    uint8_t byte = 0;
    for (int i = 0; i < 8; i++) {
        if (onewire_read_bit()) {
            byte |= (uint8_t)(1u << i);
        }
    }
    return byte;
}
