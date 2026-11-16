#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>

// One team message: what every sensor said at one instant, in the shape the
// evaluation side reads.
//
// A value the sensors did not answer for is left out of the message rather than
// sent as a zero, so a missing key always means "no reading" - which a 0 in the
// humidity field could not say on its own.
typedef struct {
    const char *team_name;

    // The time as ISO 8601 text, NULL while the clock has never been told what
    // time it is. Owned by the caller; only read during the call.
    const char *timestamp;

    float temperature_c;        // two decimal places in the message
    bool has_temperature;

    float humidity_percent;    // one decimal place
    bool has_humidity;

    int illumination_lx;       // whole lux
    bool has_illumination;
} telemetry_t;

// Enough for every field at its longest, including a 32-character team name, so a
// caller can keep the message in a local array.
#define TELEMETRY_MAX_LEN 192

// Writes the JSON object and returns its length without the terminating zero. What
// comes out is always valid JSON: a buffer too small for the whole message gets "{}"
// and a length of 2 instead of a message cut off in the middle, and a buffer of
// TELEMETRY_MAX_LEN is always big enough for that to matter.
size_t telemetry_format(const telemetry_t *reading, char *buffer, size_t buffer_size);

#endif /* TELEMETRY_H */
