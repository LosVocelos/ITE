# DHT11 humidity + temperature sensor on one pin. Public API: include/dht11.h.
# The pulse timing lives in dht11.pio, a PIO program of this folder's own.

pico_generate_pio_header(${APP_TARGET} ${CMAKE_CURRENT_LIST_DIR}/dht11.pio)

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/dht11.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
# Plain signature, as everywhere else in this project.
target_link_libraries(${APP_TARGET} hardware_pio hardware_clocks)
