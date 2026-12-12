# BH1750 ambient light sensor on an I2C bus. Public API: include/bh1750.h.
# The I2C peripheral does the timing, so there is no PIO program here.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bh1750.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
target_link_libraries(${APP_TARGET} hardware_i2c)
