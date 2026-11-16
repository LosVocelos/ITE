// The team message as text: one JSON object on one line, no whitespace to save.

#include "telemetry.h"

#include <stdarg.h>
#include <stdio.h>

// Where the next piece of the message goes, how much room is there, and whether
// every piece so far fitted.
typedef struct {
    char *cursor;
    size_t left;
    bool fitted;
} writer_t;

// Appends one piece and moves the cursor along.
//
// vsnprintf reports what it *would* have written, not what it did write, so the
// advance has to be clamped to the room that is left: trusting the return value is
// how one long field puts the cursor past the end of the buffer and every field
// after it into memory nobody owns. Because a piece can never take more than the
// room minus its terminating zero, left stays at 1 or more and the clamp below can
// never underflow.
static void write_piece(writer_t *writer, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int wrote = vsnprintf(writer->cursor, writer->left, format, args);
    va_end(args);

    if (wrote < 0 || (size_t)wrote >= writer->left) {
        writer->fitted = false;
    }

    size_t wanted = wrote > 0 ? (size_t)wrote : 0;
    size_t used = wanted < writer->left ? wanted : writer->left - 1;

    writer->cursor += used;
    writer->left -= used;
}

size_t telemetry_format(const telemetry_t *reading, char *buffer, size_t buffer_size) {
    if (buffer_size < 3) {
        if (buffer_size > 0) {
            buffer[0] = '\0';
        }
        return 0;
    }

    // Both strings go in as they are, without JSON escaping. Neither can need it
    // today: the team name is a literal from app_config.h and the timestamp is
    // strftime's digits, dashes and colons. A name taken from anywhere a person
    // types would, and this is where that would have to be added.
    writer_t writer = {.cursor = buffer, .left = buffer_size, .fitted = true};

    write_piece(&writer, "{\"team_name\":\"%s\"", reading->team_name);

    if (reading->timestamp) {
        write_piece(&writer, ",\"timestamp\":\"%s\"", reading->timestamp);
    }
    if (reading->has_temperature) {
        write_piece(&writer, ",\"temperature\":%.2f", (double)reading->temperature_c);
    }
    if (reading->has_humidity) {
        write_piece(&writer, ",\"humidity\":%.1f", (double)reading->humidity_percent);
    }
    if (reading->has_illumination) {
        write_piece(&writer, ",\"illumination\":%d", reading->illumination_lx);
    }

    write_piece(&writer, "}");

    if (!writer.fitted) {
        // Half a message is worse than none: what comes out of a buffer that was
        // too small is not valid JSON, and a caller that has to put something on
        // the wire or in a log is better off with an empty object it can see.
        buffer[0] = '{';
        buffer[1] = '}';
        buffer[2] = '\0';
        return 2;
    }

    return (size_t)(writer.cursor - buffer);
}
