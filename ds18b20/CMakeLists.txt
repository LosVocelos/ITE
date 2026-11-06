# DS18B20 temperature sensor. Public API: include/ds18b20.h.
#
# Sits on top of the 1-Wire driver and inherits whichever backend that folder
# is configured for, so this file never mentions PIO or bit-banging.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/ds18b20.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
