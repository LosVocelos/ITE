#ifndef _LWIPOPTS_H
#define _LWIPOPTS_H

// Allow standard standard Pico LwIP configuration
#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define LWIP_COMPAT_SOCKETS         0
#define LWIP_CORE_LOCKING           0
#define LWIP_NETCONN                0

// Enable IPv4, DHCP, DNS, TCP, and UDP
#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_DHCP                   1
#define LWIP_DNS                    1
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_ICMP                   1
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_IGMP                   1
#define LWIP_RAW                    1

// Network buffers and memory configuration
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    4000
#define MEMP_NUM_TCP_SEG            32
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              24
#define LWIP_NETIF_TX_SINGLE_PBUF   1

// TCP tuning
#define TCP_MSS                     1460
#define TCP_WND                     (8 * TCP_MSS)
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))

// Other settings
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0


// Extra options for the lwIP/SNTP application
// (see https://www.nongnu.org/lwip/2_1_x/group__sntp__opts.html)

// The number in opt.h's formula counts the stack's own timers and nothing else: SNTP
// and MQTT are invisible to it, and both take timeouts out of this pool - SNTP one for
// its request clock, MQTT one cyclic timer per connected client, armed as soon as the
// TCP connection opens. Running short is not a refused allocation either: sys_timeout()
// asserts, so the board panics at the first publish attempt instead of reporting an
// error. Hence both counted by hand, plus room, since an entry is a few tens of bytes.
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL+4)
#define SNTP_MAX_SERVERS            LWIP_DHCP_MAX_NTP_SERVERS
#define SNTP_GET_SERVERS_FROM_DHCP  LWIP_DHCP_GET_NTP_SRV
#define SNTP_SERVER_DNS             1
#define SNTP_SERVER_ADDRESS         "tik.cesnet.cz"
// show debug information from the lwIP/SNTP application
#define SNTP_DEBUG                  LWIP_DBG_ON
#define SNTP_PORT                   LWIP_IANA_PORT_SNTP
// verify IP addresses and port numbers of received packets
#define SNTP_CHECK_RESPONSE         2

// compensate for packet transmission delay
// do NOT enable this on RP2040 if you are using aon_timer to keep the system
// time, because it only has a 1 second resolution (see CMakeLists.txt)
#ifdef DISABLE_SNTP_COMP_ROUNDTRIP
#define   SNTP_COMP_ROUNDTRIP       0
#else
#define   SNTP_COMP_ROUNDTRIP       1
#endif

#define SNTP_STARTUP_DELAY          1
#define SNTP_STARTUP_DELAY_FUNC     (LWIP_RAND() % 5000)
#define SNTP_RECV_TIMEOUT           15000
// how often to query the NTP servers, in ms (60000 is the minimum permitted by RFC4330) 
#define SNTP_UPDATE_DELAY           3600000
#define SNTP_RETRY_TIMEOUT           SNTP_RECV_TIMEOUT
#define SNTP_RETRY_TIMEOUT_MAX       (SNTP_RETRY_TIMEOUT * 10)
#define	SNTP_RETRY_TIMEOUT_EXP       1
#define SNTP_MONITOR_SERVER_REACHABILITY    1

//* configure SNTP to use our callback functions for reading and setting the system time
#define SNTP_GET_SYSTEM_TIME(sec, us)  sntp_get_system_time_us(&(sec), &(us))
#define SNTP_SET_SYSTEM_TIME_US(sec, us)   sntp_set_system_time_us(sec, us)

//* declare our callback functions (the implementations are in ntp_system_time.c)
#include "stdint.h"
void sntp_set_system_time_us(uint32_t sec, uint32_t us);
void sntp_get_system_time_us(uint32_t *sec_ptr, uint32_t *us_ptr);


#endif /* _LWIPOPTS_H */
