/*
 * nsa-video-converter
 * Convert the North Star Advantage's internal video signals (VIDEO, HSYNC,
 * VSYNC) to VGA with a Raspberry Pi Pico.
 *
 * Copyright (c) 2022-2025 guruthree (mac-se-video-converter, which this is based on)
 * MIT licence, see LICENSE.
 *
 * Core 0: input (North Star Advantage capture, or the test pattern)
 * Core 1: VGA output
 * Settings: config.h
 */

#include "config.h"

#include <string.h>
#include <assert.h>

#include "pico/binary_info.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"
#include "pico/scanvideo.h"
#include "pico/scanvideo/composable_scanline.h"

bi_decl(bi_program_description("North Star Advantage to VGA converter"));
bi_decl(bi_1pin_with_name(PICO_DEFAULT_LED_PIN, "Status LED"));

bool led_status = false;

#include "framebuffer.h"
#include "vga_out.h"
#if INPUT_MODE == 1
#include "nsa_input.h"
#else
#include "testpattern.h"
#endif

static void core1_entry(void) {
    vga_init();
    vga_main();
}

int main(void) {
    set_sys_clock_khz(SYS_CLOCK_KHZ, true);

    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, led_status = true);

    fb_init();
    fb_font_init();

#if INPUT_MODE == 1
    nsa_init();          // sets up capture; the first VSYNC starts it
#else
    tp_init();
#endif

    multicore_launch_core1(core1_entry);

#if INPUT_MODE == 1
    nsa_main();
#else
    tp_main();
#endif

    while (1) tight_loop_contents();
}
