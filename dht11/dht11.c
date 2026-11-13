// DHT11 humidity + temperature sensor. The waveform lives in dht11.pio; this
// file arms a measurement and decodes what the state machine measured.
//
// The C side follows https://github.com/vmilea/pico_dht (MIT) in spirit, but not
// in shape: that driver measures synchronously and offers DMA, while this one
// splits start and collect like ds18b20/ does. DMA is left out on purpose - five
// RX words are quick enough to pick up by hand, and it keeps DMA channels free.

#include <stddef.h>
#include <stdio.h>

#include "dht11.h"
#include "dht11.pio.h"

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "pico/time.h"

// One state machine step per microsecond, as in the 1-Wire driver. Enough
// resolution to tell the sensor's 26 us "0" from its 70 us "1", and slow enough
// that a stretched loop cannot be mistaken for a bit.
#define SM_CLOCK_HZ 1000000u

// The sensor wants at least 18 ms of low before it answers; the program holds
// the line exactly this many microseconds. (A DHT22 wants 1 ms instead, and
// scales the same five bytes differently - those two places are all that would
// change.)
#define START_SIGNAL_US 18000u

// High pulses are timed in 2 us steps (see pulse_measurement_clocks_per_loop in
// dht11.pio), so this is the width a pulse has to exceed to count as a 1. The
// datasheet's 26..28 us and 70 us leave plenty of room around the middle.
#define LONG_PULSE_THRESHOLD_US 50u

// Start pulse 18 ms, response 20..40 us, 40 bits about 4 ms: the whole exchange
// is well under 25 ms. This deadline therefore only ever expires when the sensor
// is missing, unpowered or wired somewhere else.
#define RESPONSE_TIMEOUT_US 60000

#define PAYLOAD_SIZE 5    // humidity int, humidity dec, temperature int, temperature dec, checksum

static PIO s_pio;
static uint s_sm;
static uint s_offset;
static uint s_pin;
static bool s_claimed;
static bool s_measuring;

const char *dht11_status_text(dht11_status_t status) {
    switch (status) {
        case DHT11_NO_SENSOR:
            return "no response - sensor unplugged or unpowered?";
        case DHT11_CHECKSUM_ERROR:
            return "checksum mismatch - signal too noisy to trust";
        case DHT11_NOT_STARTED:
            return "no measurement in progress";
        case DHT11_OUT_OF_RANGE:
            return "payload is not something a DHT11 can measure";
        case DHT11_OK:
        default:
            return "ok";
    }
}

bool dht11_init(uint pin) {
    if (s_claimed) {
        dht11_deinit();
    }

    // Input with the pull-up enabled, so the line idles high before anything is
    // claimed. DHT11 modules carry a 4.7k..10k pull-up themselves; the internal
    // one of roughly 50k is a spare for a bare sensor, not for a long wire.
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);

    // Asked for the pin's range, but on this board (RP2350A, 30 GPIOs) the helper
    // ignores that and takes the first PIO with a free state machine and room for
    // the 17 instructions: pio1 holds the CYW43 program and the 1-Wire one, so
    // this one lands in pio0 - which is fine, the pin is routed below either way.
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&dht11_program, &s_pio, &s_sm,
                                                          &s_offset, pin, 1, true)) {
        printf("[DHT11 Error] No free PIO state machine for pin %d\n", pin);
        return false;
    }
    pio_gpio_init(s_pio, pin);

    s_pin = pin;
    s_claimed = true;
    s_measuring = false;

    // No stuck-line check here, unlike the 1-Wire driver: the datasheet lets the
    // sensor hold the line low while it powers up, and a sensor that never
    // releases it reports DHT11_NO_SENSOR on the first read anyway.
    return true;
}

void dht11_deinit(void) {
    if (!s_claimed) {
        return;
    }
    pio_remove_program_and_unclaim_sm(&dht11_program, s_pio, s_sm, s_offset);
    gpio_init(s_pin);   // back to a plain, unclaimed pin
    s_claimed = false;
    s_measuring = false;
}

void dht11_start_measurement(void) {
    if (!s_claimed) {
        return;
    }

    pio_sm_config c = dht11_program_get_default_config(s_offset);
    // A snapshot of clk_sys, so re-run dht11_init() after any clock change.
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (float)SM_CLOCK_HZ);
    sm_config_set_set_pins(&c, s_pin, 1);   // the program only ever flips its direction
    sm_config_set_jmp_pin(&c, s_pin);       // every `jmp pin` waits on the data line
    // Most significant bit first, so shifting the measured pulses in to the left
    // and autopushing every 8 bits leaves one byte per RX word in bits 7:0.
    sm_config_set_in_shift(&c, false, true, 8);

    // Re-initialising per measurement is also what recovers the state machine
    // after a timeout: it halts it, empties both FIFOs and clears any sticky
    // overflow from a read that was given up on.
    pio_sm_init(s_pio, s_sm, s_offset, &c);

    // The two numbers the program needs, in the counter units it works in. Both
    // are pulled into registers by hand below because the program itself never
    // pulls - it is busy timing from its very first instruction.
    pio_sm_put_blocking(s_pio, s_sm, START_SIGNAL_US / dht11_start_signal_clocks_per_loop);
    pio_sm_put_blocking(s_pio, s_sm, LONG_PULSE_THRESHOLD_US / dht11_pulse_measurement_clocks_per_loop);
    // Note the first argument: pio_encode_pull() takes (if_empty, block), so
    // (false, true) is the program's `pull block`. (true, true) assembles
    // `pull if_empty`, which silently does nothing once the OSR holds 32 bits -
    // the second pull below is then skipped, the pulse threshold keeps the start
    // pulse's 18000, every bit measures as a 0, and the sensor answers with a
    // payload of zeros.
    pio_sm_exec(s_pio, s_sm, pio_encode_pull(false, true));   // OSR = start pulse length
    pio_sm_exec(s_pio, s_sm, pio_encode_mov(pio_y, pio_osr)); // Y   = the same
    // `mov y, osr` does not consume the OSR, and the program copies it into Y
    // once per bit, so this second pull - of the threshold - covers all 40 bits.
    pio_sm_exec(s_pio, s_sm, pio_encode_pull(false, true));

    // Drive, with the output latch at 0: the line goes low and the 18 ms start
    // pulse is under way the moment the state machine is let go. Both calls are
    // for a halted state machine, which is the only moment they are allowed.
    pio_sm_set_pins_with_mask(s_pio, s_sm, 0, 1u << s_pin);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, s_pin, 1, true);
    pio_sm_set_enabled(s_pio, s_sm, true);

    s_measuring = true;
}

// Stops the state machine and hands the line back to its pull-up. Called on the
// way out of every measurement, including the ones that never got an answer and
// left the program waiting in one of its unbounded `jmp pin`s.
static void stop_measurement(void) {
    pio_sm_set_enabled(s_pio, s_sm, false);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, s_pin, 1, false);
    s_measuring = false;
}

dht11_status_t dht11_read(dht11_reading_t *reading) {
    if (!s_measuring) {
        return DHT11_NOT_STARTED;
    }

    uint8_t data[PAYLOAD_SIZE];
    absolute_time_t deadline = make_timeout_time_us(RESPONSE_TIMEOUT_US);

    // Normally this loop finds all five words already there, because the caller
    // started the measurement a while ago and used the time for something else.
    // It is a plain busy wait - 25 ms of Wi-Fi polling is what the DS18B20
    // conversion window is for.
    for (size_t i = 0; i < PAYLOAD_SIZE; i++) {
        while (pio_sm_is_rx_fifo_empty(s_pio, s_sm)) {
            if (time_reached(deadline)) {
                stop_measurement();
                return DHT11_NO_SENSOR;
            }
        }
        data[i] = (uint8_t)pio_sm_get(s_pio, s_sm);
    }

    stop_measurement();

    uint8_t sum = 0;
    for (size_t i = 0; i < PAYLOAD_SIZE - 1; i++) {
        sum += data[i];
    }
    if (sum != data[PAYLOAD_SIZE - 1]) {
        return DHT11_CHECKSUM_ERROR;
    }

    // Three payloads that are not measurements even though the checksum adds up:
    // all zeros (a sensor that answers but cannot drive the line - and 0+0+0+0
    // equals 0, so the checksum by itself cannot catch it), a humidity above
    // saturation, and the temperature sign bit set, which a sensor that measures
    // from 0 degC up has no business reporting.
    if (!(data[0] | data[1] | data[2] | data[3]) || data[0] > 100u ||
        (data[3] & 0x80u)) {
        return DHT11_OUT_OF_RANGE;
    }

    // Both decimals are plain digits, not binary fractions.
    reading->humidity_percent = (float)data[0] + 0.1f * (float)data[1];
    reading->temperature_c = (float)data[2] + 0.1f * (float)data[3];
    return DHT11_OK;
}
