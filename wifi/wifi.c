#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "wifi_credentials.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "pico/time.h"
#include "lwip/apps/sntp.h"
#include "pico/util/datetime.h"
#include "pico/aon_timer.h"
#include "pico/mutex.h"

// The networks this firmware may join, in order of preference, from
// wifi_credentials.h. An empty SSID is an unused slot; a third network is one more
// line here and two more defines there.
static const char *const s_networks[][2] = {
    {WIFI_SSID_1, WIFI_PASSWORD_1},
    {WIFI_SSID_2, WIFI_PASSWORD_2},
};

#define NETWORK_COUNT (sizeof(s_networks) / sizeof(s_networks[0]))

// Which of them the scan in progress has seen: an index into the above, or -1.
static int s_seen;

static void print_mac(void) {
    uint8_t mac[6];

    if (cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac) == 0) {
        printf("Pico 2 W MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\n",
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        printf("Failed to read MAC address\n");
    }
}

static void print_ipv4_settings(void) {
    printf("IP Address : %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
    printf("Netmask    : %s\n", ip4addr_ntoa(netif_ip4_netmask(netif_default)));
    printf("Gateway    : %s\n", ip4addr_ntoa(netif_ip4_gw(netif_default)));
}

// Waits without stopping the stack: pico_cyw43_arch_lwip_poll has no thread of its
// own, so nothing - including the scan being waited for - moves while this runs
// unless somebody keeps calling cyw43_arch_poll().
static void wifi_wait_ms(uint32_t ms) {
    absolute_time_t until = make_timeout_time_ms(ms);

    do {
        cyw43_arch_wait_for_work_until(until);
        wifi_poll();
    } while (!time_reached(until));
}

// The driver calls this once per access point it found, from inside wifi_poll().
// It prints as it goes instead of collecting a list: the driver reuses a single
// result buffer, and the one thing worth keeping after the scan is whether any of
// the wanted networks was on the list.
static int print_access_point(void *env, const cyw43_ev_scan_result_t *access_point) {
    if (!access_point) {
        return 0;
    }

    // ssid is a bare 32-byte field with a separate length; nothing promises it ends
    // in a zero, so it goes to neither printf nor strcmp directly.
    char ssid[sizeof(access_point->ssid) + 1];
    size_t len = access_point->ssid_len < sizeof(access_point->ssid)
                     ? access_point->ssid_len
                     : sizeof(access_point->ssid);
    memcpy(ssid, access_point->ssid, len);
    ssid[len] = '\0';

    printf("  %-32s rssi %4d  chan %3u  sec %u\n", ssid, access_point->rssi,
           (unsigned)access_point->channel, (unsigned)access_point->auth_mode);

    for (size_t i = 0; i < NETWORK_COUNT; i++) {
        if (s_seen < 0 && *s_networks[i][0] && strcmp(ssid, s_networks[i][0]) == 0) {
            s_seen = (int)i;
        }
    }
    return 0;
}

// One scan, printed to the console. Returns which network to join, or -1 for none.
//
// The example in pico-examples starts this from an async worker; there is nothing
// else to run here, so it is started and waited out in place.
static int wifi_scan(void) {
    cyw43_wifi_scan_options_t options = {0};

    s_seen = -1;
    printf("Scanning for networks...\n");

    if (cyw43_wifi_scan(&cyw43_state, &options, NULL, print_access_point) != 0) {
        printf("  scan refused\n");
        return -1;
    }
    while (cyw43_wifi_scan_active(&cyw43_state)) {
        wifi_wait_ms(100);
    }

    return s_seen;
}

// create a mutex to avoid reading the aon_timer at the same time as lwIP/SNTP is updating it 
auto_init_mutex(aon_timer_mutex);
static bool aon_timer_is_initialised = false;
static bool ntc_system_time_set = false;

bool wifi_time_is_set(void) {
    return ntc_system_time_set;
}


// callback for lwIP/SNTP to set the aon_timer to UTC
// we configure SNTP to call this function when it receives a valid NTP timestamp
// (see lwipopts.h)
void sntp_set_system_time_us(uint32_t sec, uint32_t us) {
    static struct timespec ntp_ts;
    ntp_ts.tv_sec = sec;
    ntp_ts.tv_nsec = us * 1000;

    if (aon_timer_is_initialised) {
        // wait up to 10ms to obtain exclusive access to the aon_timer
        if (mutex_enter_timeout_ms (&aon_timer_mutex, 10)) {
            aon_timer_set_time(&ntp_ts);
            mutex_exit(&aon_timer_mutex);   // release the mutex as soon as possible
            puts("-> updated system time from NTP");
        } else {
            puts("-> skipped NTP system time update (aon_timer was busy)");
        }
    } else {
        // the aon_timer is uninitialised so we don't need exclusive access
        aon_timer_is_initialised = aon_timer_start(&ntp_ts);
        ntc_system_time_set = true;
        puts("-> initialised system time from NTP");
    }
}

// callback for lwIP/SNTP to read system time (UTC) from the aon_timer
// we configure SNTP to call this function to read the current UTC system time,
// eg to calculate the roundtrip transmission delay (see lwipopts.h)
void sntp_get_system_time_us(uint32_t *sec_ptr, uint32_t * us_ptr) {
    static struct timespec sys_ts;
    // we don't need exclusive access because we are on the background thread
    aon_timer_get_time(&sys_ts);
    *sec_ptr = sys_ts.tv_sec;
    *us_ptr = sys_ts.tv_nsec / 1000;
}

// function for user code to safely read the system time (UTC) asynchronously
int get_time_utc(struct timespec *ts_ptr) {
    int retval = 1;
    if (mutex_enter_timeout_ms(&aon_timer_mutex, 10)) {
        aon_timer_get_time(ts_ptr);
        mutex_exit(&aon_timer_mutex);
        retval = 0;
    }
    return retval;
}

bool wifi_connect(void) {
    if (cyw43_arch_init() != 0) {
        printf("Failed to initialize CYW43 architecture\n");
        return false;
    }

    // Station mode powers the radio up, which is also what makes the MAC
    // address readable.
    cyw43_arch_enable_sta_mode();
    print_mac();

    // The wanted access point can be slow to answer or simply not in range, so the
    // whole scan is tried a few times before the network is written off; the
    // sensors do not care either way.
    for (int attempt = 1; attempt <= WIFI_SCAN_ATTEMPTS; attempt++) {
        if (attempt > 1) {
            wifi_wait_ms(WIFI_RETRY_DELAY_MS);
        }

        int network = wifi_scan();
        if (network < 0) {
            continue;
        }

        printf("Joining %s...\n", s_networks[network][0]);
        if (cyw43_arch_wifi_connect_timeout_ms(s_networks[network][0],
                                               s_networks[network][1], WIFI_AUTH,
                                               WIFI_CONNECT_TIMEOUT_MS) == 0) {
            printf("Connected successfully!\n");
            print_ipv4_settings();
            // initialise the lwIP/SNTP application
            sntp_setoperatingmode(SNTP_OPMODE_POLL);        // lwIP/SNTP also accepts SNTP_OPMODE_LISTENONLY
            sntp_init();
            
            return true;
        }

        // Found and refused: the password is wrong, or the access point changed
        // its mind between the scan and now. Another scan will see the same
        // network, so this one is worth a line of its own.
        printf("Could not join %s\n", s_networks[network][0]);
    }

    printf("[WiFi] no network after %d scans, carrying on without\n", WIFI_SCAN_ATTEMPTS);
    return false;
}
