# DS18B20 temperature sensor. Public API: include/ds18b20.h.
# Sits on top of the onewire/ driver, so it needs no hardware_* library of its own.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/ds18b20.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
