#ifndef DHT11_H
#define DHT11_H

#include <stdbool.h>

#include "pico/types.h"      // uint

// DHT11 humidity + temperature sensor on a single data line, read by the PIO
// state machine in dht11.pio.
//
// Unlike the 1-Wire bus, the sensor owns the timing once the start signal is
// over, so a measurement cannot be broken into slots the CPU feeds one at a
// time: the whole exchange runs in the state machine, which reports back with
// five bytes in its RX FIFO. PIO is used for the same reason as onewire/: the
// Wi-Fi driver's interrupts-disabled stretches would ruin bit-banged pulse
// measurement.
//
// A reading takes about 25 ms, so it is split in two like the DS18B20 read, and
// the two halves are meant to bracket something else's waiting time:
//
//   dht11_start_measurement();
//   ... up to 25 ms of something else ...
//   dht11_read(&reading);
//
// The sensor must not be queried more often than once a second (its datasheet
// suggests 2 s), and needs about a second of warm-up after power-on.

typedef enum {
    DHT11_OK = 0,

    // Fewer than five bytes arrived before the deadline. Because the line is
    // held high by the pull-up when nothing drives it, this is what a missing,
    // unpowered or unwired sensor looks like.
    DHT11_NO_SENSOR,

    // Five bytes arrived but the last one is not the sum of the other four:
    // the wiring is there, the signal is not clean.
    DHT11_CHECKSUM_ERROR,

    // Nothing was started, or the previous reading was already collected.
    DHT11_NOT_STARTED,

    // The checksum adds up but the payload is not something a DHT11 can measure:
    // all zeros, humidity over 100 %, or the temperature sign bit set. Zeros are
    // what a sensor that answers but cannot drive the line sends, and their
    // checksum is trivially correct, so this is the only thing catching it.
    DHT11_OUT_OF_RANGE,
} dht11_status_t;

// Human-readable meaning of a status, for logging.
const char *dht11_status_text(dht11_status_t status);

typedef struct {
    float humidity_percent;   // 20..90 %, +-5 %
    float temperature_c;      // 0..50 degC, +-2 degC
} dht11_reading_t;

// Claims a state machine and a pin. Safe to call with the sensor absent: the
// first dht11_read() then reports DHT11_NO_SENSOR.
bool dht11_init(uint pin);

void dht11_deinit(void);

// Starts the 18 ms start pulse; the sensor answers straight away. Calling this
// again before dht11_read() abandons the previous attempt.
void dht11_start_measurement(void);

// Collects the payload of the last started measurement. Whatever is still
// missing is waited for by spinning (there is no idle hook here, so start the
// measurement early enough that this has nothing left to wait for); after 60 ms
// without the five bytes it gives up, releases the line and reports
// DHT11_NO_SENSOR.
dht11_status_t dht11_read(dht11_reading_t *reading);

#endif /* DHT11_H */
