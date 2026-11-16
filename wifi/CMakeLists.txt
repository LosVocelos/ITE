# CYW43 Wi-Fi association. Public API: include/wifi.h.
#
# This is where the lwIP stack enters the build: pico_cyw43_arch_lwip_poll is a
# bare-metal configuration, so the stack is compiled into the executable and has to
# see lwipopts.h, which lives in include/ beside this file and reaches it through the
# include path below. CYW43_PIO_CLOCK_DIV_INT is the other thing it needs, and that
# one arrives from app_config in the root CMakeLists.txt.
#
# The three libraries after the architecture one are the clock: pico_lwip_sntp asks
# the time server, pico_aon_timer keeps that time across the RP2350's own power down,
# and pico_sync is the mutex those two and the application share it behind.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/wifi.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(${APP_TARGET} pico_cyw43_arch_lwip_poll
        pico_lwip_sntp  # LWIP sntp application
        pico_aon_timer  # high-level API for "always on" timer
        pico_sync       # thread synchronisation (mutex)
        pico_stdlib
        )