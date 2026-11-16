#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>       // struct timespec

#include "pico/cyw43_arch.h"

// Whether the clock has been told what time it is by NTP yet. Until it has, every
// reading is still valid, only the timestamps are not.
bool wifi_time_is_set(void);

// The clock's UTC time, 0 on success and nonzero if the clock was busy. Only worth
// asking once wifi_time_is_set() says there is a time to have.
int get_time_utc(struct timespec *ts_ptr);

// Brings up the CYW43, scans and prints the networks it found, and joins the
// preferred one of the two in wifi_credentials.h - then prints the MAC address and
// the lease it got back. A wanted network that is not seen is retried
// WIFI_SCAN_ATTEMPTS scans in total, WIFI_RETRY_DELAY_MS apart. Returns false when
// there is no network; the caller can keep going and retry later.
bool wifi_connect(void);

// pico_cyw43_arch_lwip_poll has no background thread, so the stack only moves
// when somebody asks it to. Call this whenever the application is otherwise
// waiting - it also services the CYW43 SDIO bus.
static inline void wifi_poll(void) {
    cyw43_arch_poll();
}

#endif /* WIFI_H */
