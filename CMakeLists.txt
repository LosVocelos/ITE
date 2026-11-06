cmake_minimum_required(VERSION 3.13)
include(pico_sdk_import.cmake)
project(pico2w_ds18b20 C CXX ASM)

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
#   * this directory on the include path, which is where lwIP looks for
#     lwipopts.h,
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

add_executable(pico2w_ds18b20 main.c)

target_link_libraries(pico2w_ds18b20
    pico_stdlib
    app_config
)

# The one executable every component adds itself to.
set(APP_TARGET pico2w_ds18b20)

# One folder per component; each adds its own sources, headers and hardware_*
# libraries to ${APP_TARGET}.
add_subdirectory(onewire)   # 1-Wire bus master
add_subdirectory(ds18b20)   # temperature sensor on that bus
add_subdirectory(wifi)      # CYW43 association

pico_enable_stdio_usb(pico2w_ds18b20 1)
pico_enable_stdio_uart(pico2w_ds18b20 0)
pico_add_extra_outputs(pico2w_ds18b20)

# Adding a sensor: copy ds18b20/ (the smallest folder), rename, adjust its
# CMakeLists.txt, and add one add_subdirectory() line above. Nothing else in
# the project changes.
#
# Note that the components are sources of one executable rather than static
# libraries on purpose: linking a pico-sdk library into a static library makes
# it compile the whole SDK dependency tree into that archive *and* into the
# executable, roughly doubling the build.
