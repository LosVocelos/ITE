# BH1750 ambient light sensor on an I2C bus. Public API: include/bh1750.h.
#
# The I2C peripheral does the timing, so there is no PIO program here and no
# claim on the instruction memory the two other sensors make.

target_sources(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bh1750.c)
target_include_directories(${APP_TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)
# Plain signature, as everywhere else in this project.
target_link_libraries(${APP_TARGET} hardware_i2c)

# -DBH1750_PROBE=1 prints the raw result register once a second and the resting
# level of the two bus lines at boot, which is how a bring-up problem that reports
# itself as "no measurement" gets told apart from the three things that look the
# same from the status alone. Off by default: firmware reports readings, not
# registers.
option(BH1750_PROBE "print the BH1750 result register and bus levels while running" OFF)
if(BH1750_PROBE)
    target_compile_definitions(${APP_TARGET} PRIVATE BH1750_PROBE)
endif()
