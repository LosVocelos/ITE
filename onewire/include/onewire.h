#ifndef ONEWIRE_H
#define ONEWIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pico/stdlib.h"

// Single-master 1-Wire bus driver, one sensor on one pin. The slot waveforms come from
// a PIO state machine, so they hold even while the CYW43 driver runs with interrupts
// disabled.
//
// The bus is open-drain: the driver only ever pulls the line low and lets go, so the
// external pull-up is required. It is also what makes an unplugged sensor detectable -
// with nobody to pull low the line stays high and onewire_reset() says no presence.
//
// Everything here blocks and wants thread mode.

// Returns false when the bus is stuck low: no pull-up, or the wiring is swapped.
bool onewire_init(uint pin);

void onewire_deinit(void);

// Runs hook() while the driver waits for the bus instead of spinning. It only ever runs
// between time slots, so however long it takes it cannot stretch one. This is where a
// poll-driven network stack gets its polling call, so a multi-millisecond transfer does
// not starve it: onewire_set_idle_hook(wifi_poll).
//
// The hook must not call back into this driver, and must be usable at that moment -
// cyw43_arch_poll() is not, before cyw43_arch_init(). NULL keeps the plain busy wait.
void onewire_set_idle_hook(void (*hook)(void));

// Reset pulse; true when a slave answered with a presence pulse.
bool onewire_reset(void);

void onewire_write_bit(bool bit);
bool onewire_read_bit(void);

void onewire_write_byte(uint8_t byte);
uint8_t onewire_read_byte(void);

// A burst of bytes, LSB first, no reset in between. Nothing reports failure: a sensor
// that drops off mid-transfer just returns garbage, which is what a CRC is for.
void onewire_write_bytes(const uint8_t *data, size_t count);
void onewire_read_bytes(uint8_t *data, size_t count);

#endif /* ONEWIRE_H */
