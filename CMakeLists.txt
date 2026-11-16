cmake_minimum_required(VERSION 3.13)
include(pico_sdk_import.cmake)
project(pico2w_sensors_blue C CXX ASM)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# ---------------------------------------------------------------------------
# Application-wide settings, shared by main.c and every component folder.
#
# Everything the SDK sources have to see lives here, because the pico-sdk
# libraries carry their .c files as INTERFACE sources and are therefore
# compiled into the executable itself:
#
#   * this directory on the include path, which is where app_config.h and
#     wifi_credentials.h live,
#   * CYW43_PIO_CLOCK_DIV_INT, which the CYW43 PIO SDIO driver is compiled
#     with.
#
# Keeping both in one INTERFACE target means no source file in the project can
# be built against a different configuration than its neighbours.
# ---------------------------------------------------------------------------
add_library(app_config INTERFACE)
target_include_directories(app_config INTERFACE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(app_config INTERFACE
    CYW43_PIO_CLOCK_DIV_INT=3
)

add_executable(pico2w_sensors_blue main.c)

target_link_libraries(pico2w_sensors_blue
    pico_stdlib
    app_config
)

# The one executable every component adds itself to.
set(APP_TARGET pico2w_sensors_blue)

# One folder per component; each adds its own sources, headers and hardware_*
# libraries to ${APP_TARGET}.
add_subdirectory(onewire)   # 1-Wire bus master
add_subdirectory(ds18b20)   # temperature sensor on that bus
add_subdirectory(dht11)     # humidity + temperature, own PIO program
add_subdirectory(bh1750)    # ambient light on I2C
add_subdirectory(wifi)      # CYW43 association
add_subdirectory(telemetry) # all readings as one JSON message
add_subdirectory(mqtt)      # ... and sends it to a broker

pico_enable_stdio_usb(pico2w_sensors_blue 1)
pico_enable_stdio_uart(pico2w_sensors_blue 0)
pico_add_extra_outputs(pico2w_sensors_blue)

# Adding a sensor: copy ds18b20/ (the smallest folder), rename, adjust its
# CMakeLists.txt, and add one add_subdirectory() line above. Nothing else in
# the project changes.
#
# A sensor that needs its own PIO program should know the budget: each of the
# two PIO blocks has 32 instruction words and four state machines, shared with
# the CYW43 driver. Right now pio1 holds the CYW43 SDIO program (7 words) and
# the 1-Wire master (12), and the DHT11 reader (17) went to pio0, which leaves 13
# words free in pio1 and 15 in pio0. A program that fits neither simply fails its
# init(): the claim helper reports the shortage rather than asserting.
#
# Note that the components are sources of one executable rather than static
# libraries on purpose: linking a pico-sdk library into a static library makes
# it compile the whole SDK dependency tree into that archive *and* into the
# executable, roughly doubling the build.
