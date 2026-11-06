# CYW43 Wi-Fi association. Public API: include/wifi.h.
#
# This is where the lwIP stack enters the build: pico_cyw43_arch_lwip_poll is a
# bare-metal configuration, so the stack is compiled into the executable and has
# to see both ../../lwipopts.h and CYW43_PIO_CLOCK_DIV_INT. Both arrive through
# app_config, which the root CMakeLists.txt links into the target.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/wifi.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(${APP_TARGET} pico_cyw43_arch_lwip_poll)
