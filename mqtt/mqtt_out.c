// The MQTT client is lwIP's own, which the SDK ships as pico_lwip_mqtt - no protocol code
// here, only the bookkeeping: connect when there is none, publish when there is, and after
// a drop try again on the next message rather than in a loop of its own.
//
// lwIP has no thread in this configuration, so its callbacks run from wifi_poll() on the
// main thread and never from an interrupt - which is why one of them may publish.

#include <stdio.h>
#include <string.h>

#include "pico/unique_id.h"   // the board's own serial number

#include "lwip/apps/mqtt.h"
#include "lwip/apps/mqtt_opts.h"
#include "lwip/ip_addr.h"

#include "app_config.h"
#include "mqtt_out.h"
#include "telemetry.h"
#include "wifi_credentials.h"

static mqtt_client_t *s_client;
static bool s_connecting;
static bool s_given_up;               // broken beyond retrying, so say so once
static bool s_reported_down;          // one line per break, not one per period
static char s_pending[TELEMETRY_MAX_LEN];

// lwIP keeps these pointers rather than copies, so they have to outlive the CONNECT. The
// client id is filled in before the first attempt; the will is left out.
static struct mqtt_connect_client_info_t s_login = {
    .keep_alive = MQTT_KEEP_ALIVE_S,
};

// A packet has to fit lwIP's output ring buffer whole, so the topic and the longest
// message together have to fit it - checked where it does no harm.
_Static_assert(4 + sizeof(MQTT_TOPIC) - 1 + TELEMETRY_MAX_LEN <= MQTT_OUTPUT_RINGBUF_SIZE,
               "MQTT_TOPIC plus the longest telemetry message must fit the output ring");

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

// Publishes json, which need not outlive the call - lwIP copies it here. Does not clear
// s_pending: the flush below passes that buffer in as json.
static void publish_now(const char *json) {
    // QoS 0, no retain: a reading is worth the period it was taken in.
    err_t err = mqtt_publish(s_client, MQTT_TOPIC, json, (u16_t)strlen(json), 0, 0,
                             publish_done, NULL);

    // A publish that was never queued reports nothing later - lwIP destroys the request on
    // the way out - so this is the only moment it can be mentioned.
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
            s_pending[0] = '\0';
        }
        return;
    }

    // Refused, timed out or dropped are the same thing from here: the next message starts
    // another attempt. lwIP has already let go of the connection by the time it calls us.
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

        // The id has to differ between boards: a broker answers a CONNECT that repeats an
        // id it already has by dropping whoever had it first, so two boards running this
        // firmware would take turns being connected.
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
        // No callback comes for an attempt that never started, so this reports itself.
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

        // Hold this one for when the link is back. Only the newest is kept: by then an
        // older reading has been overtaken anyway.
        snprintf(s_pending, sizeof(s_pending), "%s", json);
        return false;
    }

    publish_now(json);
    return true;
}
