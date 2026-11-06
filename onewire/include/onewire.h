#ifndef ONEWIRE_H
#define ONEWIRE_H

#include <stdbool.h>
#include <stdint.h>

#include "pico/stdlib.h"

// Single-master 1-Wire bus driver, one sensor on one pin.
//
// Two interchangeable backends implement this interface; pick one in
// CMakeLists.txt (ONEWIRE_BACKEND):
//
//   onewire_pio.c      - a PIO state machine generates the waveforms, so the
//                        slot timings are exact even while the CYW43 driver
//                        runs with interrupts disabled.
//   onewire_bitbang.c  - plain GPIO + busy_wait_us() with critical sections.
//
// All functions are blocking and must be called from thread mode only.

// Claims a PIO state machine (or just the GPIO, for the bit-bang backend).
// Returns false when the bus is stuck low, which usually means a missing
// pull-up resistor or swapped wiring.
bool onewire_init(uint pin);

// Releases the pin and the PIO state machine again.
void onewire_deinit(void);

// Drives a reset pulse. Returns true when a slave answered with a presence
// pulse (i.e. pulls the line low).
bool onewire_reset(void);

void onewire_write_bit(bool bit);
bool onewire_read_bit(void);

void onewire_write_byte(uint8_t byte);
uint8_t onewire_read_byte(void);

#endif /* ONEWIRE_H */
