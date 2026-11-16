#ifndef WIFI_CREDENTIALS_H
#define WIFI_CREDENTIALS_H

// Template for the local, private configuration: the Wi-Fi networks and the MQTT
// broker login. Copy it and fill it in:
//
//   cp wifi_credentials.example.h wifi_credentials.h
//
// wifi_credentials.h is in .gitignore, this file is not, so the repository keeps
// the shape of the configuration and none of the secrets.
//
// Two networks can be listed; wifi_connect() scans, prints what it finds, and
// joins the first of these two it sees. An SSID left empty leaves that slot
// unused, so one network is a complete configuration.
//
// Both are joined with WIFI_AUTH from app_config.h, i.e. plain WPA2-PSK. An open
// network or a WPA3-only one needs that define looked at first.

#define WIFI_SSID_1     "replace-me"
#define WIFI_PASSWORD_1 "replace-me"

#define WIFI_SSID_2     ""
#define WIFI_PASSWORD_2 ""

// The broker named by MQTT_BROKER_ADDRESS and MQTT_TOPIC in app_config.h, which are
// not secret and so stay there. Left empty, the CONNECT goes out without a login -
// only useful for a broker that allows anonymous clients.
#define MQTT_USERNAME "replace-me"
#define MQTT_PASSWORD "replace-me"

#endif /* WIFI_CREDENTIALS_H */
