# The team message: all sensor readings as one JSON object. Public API: include/telemetry.h.
#
# Formatting and nothing else - no sensors, no clock, no socket - so it needs no
# hardware_* library and no target_link_libraries() line.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/telemetry.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
