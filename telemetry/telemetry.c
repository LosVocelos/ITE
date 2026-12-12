// The team message as text: one JSON object on one line, no whitespace to save.

#include "telemetry.h"

#include <stdarg.h>
#include <stdio.h>

// Where the next piece goes, how much room is left, and whether everything so far fitted.
typedef struct {
    char *cursor;
    size_t left;
    bool fitted;
} writer_t;

// Appends one piece and moves the cursor along. vsnprintf reports what it *would* have
// written, so the advance is clamped to the room left - otherwise one long field puts the
// cursor past the end of the buffer. A piece never takes more than the room minus its
// terminating zero, so `left` stays at 1 or more and the clamp cannot underflow.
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

    // No JSON escaping on either string: the team name is a literal from app_config.h and
    // the timestamp is strftime's digits and dashes. A name from anywhere else would need
    // it added here.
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
        // Half a message is worse than none: out of a buffer that was too small comes
        // invalid JSON, and an empty object is at least something a parser accepts.
        buffer[0] = '{';
        buffer[1] = '}';
        buffer[2] = '\0';
        return 2;
    }

    return (size_t)(writer.cursor - buffer);
}
