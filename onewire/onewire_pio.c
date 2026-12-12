// 1-Wire backend: PIO state machine. The whole waveform comes from onewire.pio, so the
// timings hold no matter what the CPU is doing - which matters because the CYW43 driver
// runs its SDIO transfers with interrupts disabled for tens of microseconds at a time.

#include <stdio.h>

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "onewire.h"
#include "onewire.pio.h"

// Slot word layout, see onewire.pio
#define SLOT_LOW(us)    (((uint32_t)(us) & 0x0FFFu) << 0)
#define SLOT_SAMPLE(us) (((uint32_t)(us) & 0x00FFu) << 12)
#define SLOT_HOLD(us)   (((uint32_t)(us) & 0x0FFFu) << 20)

// Slot timings in microseconds, from the DS18B20 datasheet. Not quite what comes out of
// the pin: every delay in onewire.pio is a `jmp x--` that runs counter + 1 times and the
// direction flips cost a cycle each, so a held-low time is +2 us, a sample lands +6 us
// late and a whole slot is +9..12 us. With these numbers: reset low 482 us, presence
// read 74 us after release (allowed 60..240), write-0 low 62 us, read sample 13 us after
// the falling edge in a 72 us slot. tools/piotrace.py checks the arithmetic.
#define T_RESET_LOW    480
#define T_RESET_SAMPLE 70
#define T_RESET_HOLD   410

#define T_WRITE1_LOW   6    // spec: at most 15 us
#define T_WRITE1_HOLD  64
#define T_WRITE0_LOW   60   // spec: at least 60 us, the +2 is the margin
#define T_WRITE0_HOLD  10

// tRDV: the slave guarantees its data only 15 us after the falling edge and the sample
// lands at t_low + t_sample + 6, so t_sample is deliberately tiny - 7 sampled at 16 us,
// just outside the window. Widening the slot rather than the wait keeps the 60 us
// minimum.
#define T_READ_LOW     3
#define T_READ_SAMPLE  4    // -> sample 13 us after the falling edge
#define T_READ_HOLD    53   // -> 72 us slot

static PIO s_pio;
static uint s_sm;
static uint s_offset;
static uint s_pin;
static bool s_claimed;

static void (*s_idle_hook)(void);

void onewire_set_idle_hook(void (*hook)(void)) {
    s_idle_hook = hook;
}

// pio_sm_put_blocking() and pio_sm_get_blocking(), except the hook runs while the FIFO is
// not ready. Both waits fall between slots by construction: the state machine starts a
// slot by pulling, so an empty TX FIFO means it is idle with the bus released, and the
// RX word only appears once a slot is over.
static void slot_put(uint32_t slot) {
    while (pio_sm_is_tx_fifo_full(s_pio, s_sm)) {
        if (s_idle_hook) {
            s_idle_hook();
        }
    }
    pio_sm_put(s_pio, s_sm, slot);
}

static uint32_t slot_get(void) {
    while (pio_sm_is_rx_fifo_empty(s_pio, s_sm)) {
        if (s_idle_hook) {
            s_idle_hook();
        }
    }
    return pio_sm_get(s_pio, s_sm);
}

// Inert before a successful onewire_init(): feeding a state machine that is not running
// would wait forever for a FIFO nothing drains.
static void onewire_slot(uint32_t slot) {
    if (!s_claimed) {
        return;
    }
    slot_put(slot);
}

static bool onewire_slot_and_sample(uint32_t slot) {
    if (!s_claimed) {
        return false;
    }
    slot_put(slot);
    return slot_get() != 0;
}

bool onewire_init(uint pin) {
    if (s_claimed) {
        onewire_deinit();
    }

    // Pad set up before it is handed to the PIO: high-impedance, output latch 0, internal
    // pull-up as a spare. That one is ~50k and cannot drive the bus, so the external 4.7k
    // stays mandatory - and the pin must not touch a bus above 3.3 V.
    gpio_init(pin);
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);

    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&onewire_program, &s_pio, &s_sm,
                                                          &s_offset, pin, 1, true)) {
        printf("[1-Wire Error] No free PIO state machine for pin %d\n", pin);
        return false;
    }

    // Without this the state machine drives nothing but its own registers.
    pio_gpio_init(s_pio, pin);

    pio_sm_config c = onewire_program_get_default_config(s_offset);
    sm_config_set_out_pins(&c, pin, 1);   // direction is flipped via SET
    sm_config_set_set_pins(&c, pin, 1);
    sm_config_set_in_pins(&c, pin);
    // One state machine step per microsecond, from a snapshot of clk_sys - call this
    // again if the system clock ever changes.
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / 1000000.0f);
    // Autopull off: the program issues its own `pull block`, keeping the wait-for-work in
    // the slot preamble instead of mid-slot.
    sm_config_set_out_shift(&c, true, false, 32);
    sm_config_set_in_shift(&c, true, true, 32);   // one RX word per sampled slot

    pio_sm_init(s_pio, s_sm, s_offset, &c);
    pio_sm_set_pins_with_mask(s_pio, s_sm, 0, 1u << pin);         // open-drain: latch stays 0
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, pin, 1, false);   // leave the bus idle
    pio_sm_set_enabled(s_pio, s_sm, true);

    s_pin = pin;
    s_claimed = true;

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
    gpio_init(s_pin);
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

// Bit by bit, because both PIO FIFOs are only four words deep: a fifth slot pushed before
// the previous bit came back would drop one silently. Autopush packing a byte into one RX
// word would need the whole transfer queued at once, and the reset pulse padded to a byte
// to keep the words aligned - not worth it for the few milliseconds a scratchpad read
// takes now that the idle hook covers that.
uint8_t onewire_read_byte(void) {
    uint8_t byte = 0;
    for (int i = 0; i < 8; i++) {
        if (onewire_read_bit()) {
            byte |= (uint8_t)(1u << i);
        }
    }
    return byte;
}

void onewire_write_bytes(const uint8_t *data, size_t count) {
    while (count--) {
        onewire_write_byte(*data++);
    }
}

void onewire_read_bytes(uint8_t *data, size_t count) {
    while (count--) {
        *data++ = onewire_read_byte();
    }
}
