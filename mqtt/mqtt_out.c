// The MQTT client is lwIP's own, which the SDK ships as pico_lwip_mqtt, so none of
// the protocol is here - only the bookkeeping around it: connect when there is no
// connection, publish over it when there is one, and after a drop try again on the
// next message rather than in a loop of its own.
//
// Everything below runs on the main thread. lwIP has no thread in this
// configuration (pico_cyw43_arch_lwip_poll), so its callbacks are called from
// wifi_poll() inside whatever the sample loop is waiting in, never from an
// interrupt - which is why a callback here may publish.

#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/unique_id.h"   // the board's own serial number

#include "lwip/apps/mqtt.h"
#include "lwip/apps/mqtt_opts.h"    // MQTT_OUTPUT_RINGBUF_SIZE, checked below
#include "lwip/ip_addr.h"

#include "app_config.h"
#include "mqtt_out.h"
#include "telemetry.h"        // TELEMETRY_MAX_LEN, how long a message can be
#include "wifi_credentials.h"

static mqtt_client_t *s_client;
static bool s_connecting;
static bool s_given_up;               // broken beyond retrying, so say so once
static bool s_reported_down;          // one line per break, not one per ten seconds
static char s_pending[TELEMETRY_MAX_LEN];

// lwIP keeps these pointers rather than copies, so what they point at has to outlive
// the CONNECT: the client id is filled in before the first attempt, the rest are
// string literals. The will is left out; nobody is subscribed to it.
static struct mqtt_connect_client_info_t s_login = {
    .keep_alive = MQTT_KEEP_ALIVE_S,      // the broker expects pings inside this
};

static void report_down(const char *reason) {
    if (!s_reported_down) {
        printf("[MQTT] %s\n", reason);
        s_reported_down = true;
    }
}

static void publish_done(void *arg, err_t err) {
    (void) arg;

    if (err != ERR_OK) {
        printf("[MQTT] the broker refused a message (%d)\n", (int)err);
    }
}

// lwIP builds a packet in its output ring buffer and a publish that does not fit there
// whole is refused with ERR_MEM - so the topic and the longest message together have to
// stay under MQTT_OUTPUT_RINGBUF_SIZE, here with two bytes for the fixed header and two
// more spare. Checked where it does no harm rather than as a message that never arrives.
_Static_assert(4 + sizeof(MQTT_TOPIC) - 1 + TELEMETRY_MAX_LEN <= MQTT_OUTPUT_RINGBUF_SIZE,
               "MQTT_TOPIC plus the longest telemetry message must fit the output ring");

// Publishes json. It is not this function's place to say goodbye to the message: the
// caller holding a buffered one below passes that buffer in as json, so clearing it here
// would clear what is about to be sent and publish an empty payload - which is what it
// did before, and what a subscriber then reads as b''.
static void publish_now(const char *json) {
    // QoS 0, no retain: the readings are worth the minute they were taken in, and the
    // next one is on its way. lwIP copies the payload out here, so json does not have
    // to outlive the call.
    err_t err = mqtt_publish(s_client, MQTT_TOPIC, json, (u16_t)strlen(json), 0, 0,
                             publish_done, NULL);

    // A publish that was never queued reports nothing later - lwIP destroys the request
    // on the way out - so this is the only moment anything can be said about it.
    if (err != ERR_OK) {
        printf("[MQTT] message not sent (%d)\n", (int)err);
    }
}

static void connection_changed(mqtt_client_t *client, void *arg,
                               mqtt_connection_status_t status) {
    (void) arg;

    s_connecting = false;

    if (status == MQTT_CONNECT_ACCEPTED) {
        printf("[MQTT] connected to %s\n", MQTT_BROKER_ADDRESS);
        s_reported_down = false;

        if (s_pending[0]) {
            publish_now(s_pending);       // the message that waited this out
            s_pending[0] = '\0';          // owed no longer, whatever came of the attempt
        }
        return;
    }

    // Refused, timed out or dropped mean the same thing from here: nothing is
    // connected, and the next message starts another attempt by itself. This only
    // hands the socket back - lwIP keeps the client for the next attempt, and lwIP
    // has already let go of the connection by the time it calls us.
    mqtt_disconnect(client);

    char reason[64];
    snprintf(reason, sizeof(reason), "not connected to %s (%d)", MQTT_BROKER_ADDRESS,
             (int)status);
    report_down(reason);
}

static void connect_to_broker(void) {
    static ip_addr_t broker;            // parsed once, kept across the retries
    static char client_id[sizeof(TEAM_NAME) + 1 + 2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];

    if (!s_client) {
        if (!ipaddr_aton(MQTT_BROKER_ADDRESS, &broker)) {
            printf("[MQTT] %s is neither an address nor something I can look up\n",
                   MQTT_BROKER_ADDRESS);
            s_given_up = true;
            return;
        }

        // The client id has to differ between boards: a broker answers a CONNECT that
        // repeats an id it already has by dropping the client that had it first, so
        // two boards running this firmware would take turns being connected. The
        // RP2350's own serial number is the nearest thing that differs between them.
        char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
        pico_get_unique_board_id_string(serial, sizeof(serial));
        snprintf(client_id, sizeof(client_id), TEAM_NAME "-%s", serial);

        s_login.client_id = client_id;
        s_login.client_user = MQTT_USERNAME[0] ? MQTT_USERNAME : NULL;
        s_login.client_pass = MQTT_PASSWORD[0] ? MQTT_PASSWORD : NULL;

        s_client = mqtt_client_new();
        if (!s_client) {
            printf("[MQTT] no client slot free, giving up\n");
            s_given_up = true;
            return;
        }
    }

    s_connecting = true;
    if (mqtt_client_connect(s_client, &broker, MQTT_BROKER_PORT, connection_changed,
                            NULL, &s_login) != ERR_OK) {
        // No callback will come for an attempt that never started, so this one has to
        // report itself and let the next message try again.
        s_connecting = false;
        report_down("out of memory to even reach the broker");
    }
}

bool mqtt_out_publish(const char *json) {
    if (s_given_up) {
        return false;
    }

    if (!s_client || !mqtt_client_is_connected(s_client)) {
        if (!s_connecting) {
            connect_to_broker();
        }

        // Hold on to this message for the moment the link is back. Only the newest is
        // kept: by the time a broker is worth talking to again, an older reading has
        // been overtaken by the next one anyway.
        snprintf(s_pending, sizeof(s_pending), "%s", json);
        return false;
    }

    publish_now(json);
    return true;
}
