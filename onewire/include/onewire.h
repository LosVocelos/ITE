#ifndef ONEWIRE_H
#define ONEWIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pico/stdlib.h"

// Single-master 1-Wire bus driver, one sensor on one pin.
//
// Two interchangeable backends implement this interface; pick one with
// -DONEWIRE_BACKEND (see onewire/CMakeLists.txt):
//
//   onewire_pio.c      - a PIO state machine generates the waveforms, so the
//                        slot timings are exact even while the CYW43 driver
//                        runs with interrupts disabled.
//   onewire_bitbang.c  - plain GPIO + busy_wait_us() with critical sections.
//
// The bus is open-drain: the driver only ever pulls the line low and lets go,
// so it needs the external pull-up resistor on the signal line. That resistor
// is also what makes an unplugged sensor detectable - with nobody to pull low,
// the line simply stays high and onewire_reset() reports no presence pulse.
//
// All functions are blocking and must be called from thread mode only. The
// blocking ones wait on the bus rather than sleeping, so a long transfer
// (reading a scratchpad costs a few milliseconds) would otherwise hold up
// everything else in the main loop - see onewire_set_idle_hook().

// Claims a PIO state machine (or just the GPIO, for the bit-bang backend).
// Returns false when the bus is stuck low, which usually means a missing
// pull-up resistor or swapped wiring.
bool onewire_init(uint pin);

// Releases the pin and the PIO state machine again.
void onewire_deinit(void);

// Runs hook() while the driver waits for the bus, instead of spinning. The
// hook only ever runs between time slots - the state machine is either still
// waiting for its next slot or has already finished one - so however long it
// takes, it cannot stretch a slot. Passing NULL (the default) keeps the plain
// busy wait.
//
// This is where an application with a poll-driven network stack installs its
// polling call, so a multi-millisecond transfer does not starve it:
//
//   onewire_set_idle_hook(wifi_poll);
//
// Two rules: hook() must not call back into this driver (it would restart a
// transfer in the middle of one), and it must be safe to call at that moment -
// cyw43_arch_poll(), for instance, is not usable before cyw43_arch_init().
void onewire_set_idle_hook(void (*hook)(void));

// Drives a reset pulse. Returns true when a slave answered with a presence
// pulse (i.e. pulls the line low).
bool onewire_reset(void);

void onewire_write_bit(bool bit);
bool onewire_read_bit(void);

void onewire_write_byte(uint8_t byte);
uint8_t onewire_read_byte(void);

// Runs a burst of bytes, LSB first, without a reset in between. Nothing here
// reports failure: a sensor that drops off mid-transfer shows up as garbage
// bytes, which the caller is expected to catch with a CRC (see ds18b20.c).
void onewire_write_bytes(const uint8_t *data, size_t count);
void onewire_read_bytes(uint8_t *data, size_t count);

#endif /* ONEWIRE_H */
