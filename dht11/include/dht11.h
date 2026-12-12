#ifndef DHT11_H
#define DHT11_H

#include <stdbool.h>

#include "pico/types.h"      // uint

// DHT11 humidity + temperature sensor on one data line, read by the PIO program in
// dht11.pio (based on vmilea/pico_dht, MIT - attributed there).
//
// The sensor owns the timing once the start signal is over, so the whole exchange runs in
// the state machine, which reports back five bytes in its RX FIFO. That takes about
// 25 ms, so it is split in two like the DS18B20 read and the halves bracket something
// else's waiting time:
//
//   dht11_start_measurement();
//   ... up to 25 ms of something else ...
//   dht11_read(&reading);
//
// Not more often than once a second (its datasheet suggests 2 s), and it wants about a
// second of warm-up after power-on.

typedef enum {
    DHT11_OK = 0,

    // Fewer than five bytes arrived before the deadline: missing, unpowered or unwired.
    DHT11_NO_SENSOR,

    // Five bytes arrived, the last is not their sum: wiring there, signal not clean.
    DHT11_CHECKSUM_ERROR,

    // Nothing was started, or the previous reading was already collected.
    DHT11_NOT_STARTED,

    // Checksum fine, payload impossible: all zeros, humidity over 100 %, or a negative
    // temperature. Zeros are what a sensor that answers but cannot drive the line sends,
    // and their checksum is trivially correct, so this is the only thing catching it.
    DHT11_OUT_OF_RANGE,
} dht11_status_t;

const char *dht11_status_text(dht11_status_t status);

typedef struct {
    float humidity_percent;   // 20..90 %, +-5 %
    float temperature_c;      // 0..50 degC, +-2 degC
} dht11_reading_t;

// Safe to call with the sensor absent: the first read reports it.
bool dht11_init(uint pin);

void dht11_deinit(void);

// The 18 ms start pulse; the sensor answers straight away. Calling this again before
// dht11_read() abandons the previous attempt.
void dht11_start_measurement(void);

// The payload of the last started measurement. What is still missing is spun for (no
// idle hook here, so start it early enough that nothing is left to wait for); after 60 ms
// it gives up, releases the line and reports DHT11_NO_SENSOR.
dht11_status_t dht11_read(dht11_reading_t *reading);

#endif /* DHT11_H */
