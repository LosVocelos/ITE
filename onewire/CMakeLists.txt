# 1-Wire bus master for one sensor on one pin. Public API: include/onewire.h.
#
# Two interchangeable implementations, chosen with
#   -DONEWIRE_BACKEND=pio       (default) waveforms from a PIO state machine
#   -DONEWIRE_BACKEND=bitbang   GPIO + busy_wait_us() with critical sections

set(ONEWIRE_BACKEND "pio" CACHE STRING "1-Wire driver implementation")
set_property(CACHE ONEWIRE_BACKEND PROPERTY STRINGS pio bitbang)

if(ONEWIRE_BACKEND STREQUAL "pio")
    set(ONEWIRE_SOURCE onewire_pio.c)
    set(ONEWIRE_LIBS hardware_clocks hardware_pio)
    # Turns onewire.pio into onewire.pio.h and puts it on the include path.
    pico_generate_pio_header(${APP_TARGET} ${CMAKE_CURRENT_LIST_DIR}/onewire.pio)
elseif(ONEWIRE_BACKEND STREQUAL "bitbang")
    set(ONEWIRE_SOURCE onewire_bitbang.c)
    set(ONEWIRE_LIBS hardware_sync)
else()
    message(FATAL_ERROR "ONEWIRE_BACKEND must be 'pio' or 'bitbang', got '${ONEWIRE_BACKEND}'")
endif()

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/${ONEWIRE_SOURCE})
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
# Plain signature: the root CMakeLists.txt uses it too, and CMake forbids
# mixing the two on one target.
target_link_libraries(${APP_TARGET} ${ONEWIRE_LIBS})
