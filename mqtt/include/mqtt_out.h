#ifndef MQTT_OUT_H
#define MQTT_OUT_H

#include <stdbool.h>

// Hands one telemetry message to the broker in app_config.h, on MQTT_TOPIC, QoS 0 and
// unstored. Nothing here waits for the broker: with no connection the message is kept -
// the newest one only - and the connection retried, so a broker that is slow, refusing or
// gone costs a line on the console and not the round of measurements.
//
// Returns whether the broker took the message just now.
bool mqtt_out_publish(const char *json);

#endif /* MQTT_OUT_H */
