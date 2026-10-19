cmake_minimum_required(VERSION 3.13)
include(pico_sdk_import.cmake)
project(pico2w_wifi_scan C CXX ASM)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(pico2w_wifi_scan main.c)

target_include_directories(pico2w_wifi_scan PRIVATE ${CMAKE_CURRENT_LIST_DIR})

# Set clock divider to 3 for stable 25 MHz SPI on RP2350
target_compile_definitions(pico2w_wifi_scan PRIVATE
    CYW43_PIO_CLOCK_DIV_INT=3
)

target_link_libraries(pico2w_wifi_scan
    pico_stdlib
    pico_cyw43_arch_lwip_poll
)

pico_enable_stdio_usb(pico2w_wifi_scan 1)
pico_enable_stdio_uart(pico2w_wifi_scan 0)
pico_add_extra_outputs(pico2w_wifi_scan)
