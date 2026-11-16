# The team message: all sensor readings as one JSON object.
# Public API: include/telemetry.h.
#
# Formatting and nothing else - no sensors, no clock, no socket - which is what
# lets the same message be printed on the console today and posted to the
# evaluation server later without moving code around. Needs no hardware_* library,
# so there is no target_link_libraries() line here either.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/telemetry.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
