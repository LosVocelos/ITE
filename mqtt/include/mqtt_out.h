#ifndef MQTT_OUT_H
#define MQTT_OUT_H

#include <stdbool.h>

// Hands one telemetry message to the broker named in app_config.h, on MQTT_TOPIC,
// QoS 0 and unstored - the same shape the exercise's Python client publishes.
//
// Nothing in here waits for the broker: the connection is asynchronous and the
// calls are made from the sample loop, so a broker that is slow, refusing or gone
// costs one line on the console and not the round of measurements. While the link
// is down the newest message is kept and sent when it comes back, which also covers
// a board that booted before the Wi-Fi had finished joining.
//
// Returns whether the broker took the message just now.
bool mqtt_out_publish(const char *json);

#endif /* MQTT_OUT_H */
