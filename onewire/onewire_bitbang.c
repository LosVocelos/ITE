// 1-Wire backend: bit-banging on the CPU.
//
// This is the original driver, kept as a fallback (ONEWIRE_BACKEND=bitbang in
// CMakeLists.txt) and as a reference for what onewire.pio does in hardware.
// Every slot is wrapped in a critical section, because an interrupt landing in
// the middle of a slot - for example from the CYW43 SDIO driver - stretches it
// enough to corrupt the transfer.

#include <stdio.h>

#include "hardware/sync.h"
#include "onewire.h"

static uint s_pin;

bool onewire_init(uint pin) {
    s_pin = pin;
    gpio_init(pin);
    gpio_put(pin, 0);                   // prime the output buffer with 0
    gpio_set_dir(pin, GPIO_IN);         // high-Z, the pull-up holds the line high
    gpio_pull_up(pin);                  // internal pull-up as a backup

    busy_wait_us(10);
    if (!gpio_get(pin)) {
        printf("[1-Wire Error] Pin %d is stuck LOW! (Check wiring/resistor)\n", pin);
        return false;
    }
    return true;
}

void onewire_deinit(void) {
    gpio_init(s_pin);
}

static inline void onewire_drive_low(void) {
    gpio_set_dir(s_pin, GPIO_OUT);
}

static inline void onewire_release(void) {
    gpio_set_dir(s_pin, GPIO_IN);
}

// Ignored on purpose. A bit-banged slot is one unbroken stretch of GPIO writes
// inside a critical section, so there is no gap inside a slot to hand the CPU
// over in, and yielding between slots would buy microseconds at a time. This
// backend therefore blocks the caller for whole transfers while the PIO one
// does not. Sensor readings stay comparable between the two builds either way;
// just do not read a Wi-Fi hiccup in this build as evidence about slot
// stretching, because the missing polling is a second difference.
void onewire_set_idle_hook(void (*hook)(void)) {
    (void)hook;
}

bool onewire_reset(void) {
    onewire_drive_low();
    busy_wait_us(480);                  // reset pulse

    uint32_t interrupts = save_and_disable_interrupts();
    onewire_release();
    busy_wait_us(70);
    bool presence = !gpio_get(s_pin);   // a sensor pulls low to say hello
    restore_interrupts(interrupts);

    busy_wait_us(410);                  // finish the 480 us slot
    return presence;
}

void onewire_write_bit(bool bit) {
    uint32_t interrupts = save_and_disable_interrupts();
    if (bit) {
        onewire_drive_low();
        busy_wait_us(6);
        onewire_release();
        busy_wait_us(64);
    } else {
        onewire_drive_low();
        busy_wait_us(60);
        onewire_release();
        busy_wait_us(10);
    }
    restore_interrupts(interrupts);
}

bool onewire_read_bit(void) {
    uint32_t interrupts = save_and_disable_interrupts();
    onewire_drive_low();
    busy_wait_us(3);
    onewire_release();
    busy_wait_us(10);
    bool bit = gpio_get(s_pin);
    busy_wait_us(55);
    restore_interrupts(interrupts);
    return bit;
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
