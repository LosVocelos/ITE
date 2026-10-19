cmake_minimum_required(VERSION 3.13)
include(pico_sdk_import.cmake)
project(pico2w_ds18b20 C CXX ASM)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(pico2w_ds18b20 main.c)

target_include_directories(pico2w_ds18b20 PRIVATE ${CMAKE_CURRENT_LIST_DIR})

target_compile_definitions(pico2w_ds18b20 PRIVATE
    CYW43_PIO_CLOCK_DIV_INT=3
)

target_link_libraries(pico2w_ds18b20
    pico_stdlib
    pico_cyw43_arch_lwip_poll
    hardware_sync
)

pico_enable_stdio_usb(pico2w_ds18b20 1)
pico_enable_stdio_uart(pico2w_ds18b20 0)
pico_add_extra_outputs(pico2w_ds18b20)
