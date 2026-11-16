# Publishing the telemetry message over MQTT. Public API: include/mqtt_out.h.
#
# pico_lwip_mqtt is lwIP's own MQTT client (src/apps/mqtt/mqtt.c), compiled into the
# executable against the same lwipopts.h the rest of the stack sees. It needs nothing
# of its own there: the defaults in lwip/apps/mqtt_opts.h - one client slot, thirty
# seconds to answer a publish - are enough for one publisher.
#
# pico_unique_id is only the ROM call that reads the RP2350's serial number, which
# keeps two boards from sharing an MQTT client id.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/mqtt_out.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(${APP_TARGET} pico_lwip_mqtt pico_unique_id)
