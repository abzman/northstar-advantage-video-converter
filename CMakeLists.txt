cmake_minimum_required(VERSION 3.13)

# the Raspberry Pi VGA demo board layout (Pimoroni / pi3g / DIY)
set(PICO_BOARD vgaboard CACHE STRING "Board type")

include(pico_sdk_import.cmake)
include(pico_extras_import.cmake)

project(nsa-video-converter C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(nsa main.c)

target_include_directories(nsa PRIVATE ${CMAKE_CURRENT_LIST_DIR})

# one 640 pixel line is 322 words of scanvideo tokens
target_compile_definitions(nsa PRIVATE
    PICO_SCANVIDEO_MAX_SCANLINE_BUFFER_WORDS=330
)

target_link_libraries(nsa
    pico_stdlib
    pico_multicore
    pico_sync
    hardware_pio
    hardware_dma
    pico_scanvideo_dpi
)

pico_set_program_name(nsa "nsa-video-converter")
pico_enable_stdio_usb(nsa 0)
pico_enable_stdio_uart(nsa 0)
pico_add_extra_outputs(nsa)
