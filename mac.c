/*
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2022-2025 guruthree
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

// trying to capture video output from a Macintosh SE Logic Board and convert to VGA
// or convert to monochrome composite video

// some related information
// http://www.waveguide.se/?article=compact-mac-video-adapter
// https://tinkerdifferent.com/threads/warpse-25-mhz-68hc000-based-accelerator-for-mac-se.253/page-11#post-10080
// http://www.mac.linux-m68k.org/devel/plushw.php
// https://nerdhut.de/2016/06/26/macintosh-classic-crt-1/


// CHOOSE OUTPUT VIDEO TYPE (uncomment to select)
#define OUTPUT_MODE 0 // VGA
//#define OUTPUT_MODE 1 // Composite

// CHOOSE INPUT SOURCE (uncomment to select)
//#define INPUT_MODE 0 // Mac Plus/SE/Classic logic board (se.h)
#define INPUT_MODE 1 // standalone moving test pattern, no Mac needed (testpattern.h)
// add further sources here, e.g. INPUT_MODE 2, see README_TESTPATTERN.md

// if the video signal coming from the mac is inverted for some reason, change to 1
// (the test pattern compensates for this, so it always looks the same)
#define INVERTED_SIGNAL 0

//#include <stdio.h>
#include <string.h>

#include "pico/binary_info.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h" // needed as of SDK 2.0.0

#if OUTPUT_MODE == 0
#include "pico/scanvideo.h"
#include "pico/scanvideo/composable_scanline.h"
#include "pico/sync.h"
#endif

#if INPUT_MODE == 0
#include "videoinput.pio.h"
#endif
#if OUTPUT_MODE == 1
#include "dac.pio.h"
#endif

// need an even divisor of the pixel clock for the system clock
// for both the SE and VGA
// 188/15.6672 = 12 for the SE
// 188/37.6 = 5 for VGA
// 188/10.44 = 18 for Composite Video

#define CLOCK_SPEED 188e6

bool led_status = false;
bi_decl(bi_1pin_with_name(PICO_DEFAULT_LED_PIN, "Status LED"));
#if INPUT_MODE == 0
#include "se.h"
#elif INPUT_MODE == 1
#include "testpattern.h"
#endif
#if OUTPUT_MODE == 0
#include "vga.h"
#elif OUTPUT_MODE == 1
#include "composite.h"
#endif

void core1_entry();

int main() {
    // set clock speed
    set_sys_clock_khz(CLOCK_SPEED/1e3, true);

    stdio_init_all(); // need to get VGA output working so that there's some isolation from the PC?

    // initialise onboard LED for debug flashing
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);

#if INPUT_MODE == 1
    // have a picture ready before the output starts reading the buffer
    testpattern_init();
#endif

    sleep_ms(1000);
    gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);

    // launch VGA on core1
    multicore_launch_core1(core1_entry);
    sleep_ms(1000);

    gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);

#if INPUT_MODE == 0
    // setup everything for video capture
    se_init();
    se_main();
#elif INPUT_MODE == 1
    // generate the moving test pattern forever
    testpattern_main();
#endif

    // should never reach here
    while (1) {
        sleep_ms(1);
    }
}

// all things VGA
void core1_entry() {

#if OUTPUT_MODE == 0
    vga_init();
    vga_main();
#elif OUTPUT_MODE == 1
    composite_init();
    composite_main();
#endif

    // should never reach here
    while (1) {
        sleep_ms(1);
    }
}
