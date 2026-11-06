#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stdint.h>

#include "pico/cyw43_arch.h"

// Brings up the CYW43, joins the access point from app_config.h and prints the
// MAC address plus the lease it got back. Returns false when the network is
// not usable; the caller can keep going and retry later.
bool wifi_connect(void);

// pico_cyw43_arch_lwip_poll has no background thread, so the stack only moves
// when somebody asks it to. Call this whenever the application is otherwise
// waiting - it also services the CYW43 SDIO bus.
static inline void wifi_poll(void) {
    cyw43_arch_poll();
}

#endif /* WIFI_H */
