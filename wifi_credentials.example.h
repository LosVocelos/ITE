#ifndef WIFI_CREDENTIALS_H
#define WIFI_CREDENTIALS_H

// Template for the local Wi-Fi configuration. Copy it and fill it in:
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

#endif /* WIFI_CREDENTIALS_H */
