/*
 * nsa-video-converter: VGA output, 640x480 @ ~60 Hz with each 640x240 line
 * shown twice. Runs on core 1 with the pico-extras scanvideo library
 * (uses pio0 and DMA channels 0-2).
 * MIT licence, see LICENSE. Based on vga.h from mac-se-video-converter
 * by guruthree, itself loosely based on the pico-playground test_pattern.
 */

#ifndef VGA_OUT_H
#define VGA_OUT_H

// 640x480 with the standard 800 x 525 timing (monitors expect exactly
// 800 clocks per line in this mode and resample wrongly otherwise). The
// pixel clock is the system clock divided by the whole number nearest
// 25 MHz, so the refresh rate is a little under 60 Hz for most system
// clocks (189 MHz / 8 = 23.625 MHz -> 56.25 Hz, 192 / 8 -> 57.1 Hz).
#define VGA_SYS_HZ (SYS_CLOCK_KHZ * 1000)
#define VGA_DIV ((VGA_SYS_HZ + 12500000) / 25000000)
#if (VGA_SYS_HZ % VGA_DIV) != 0
#error "SYS_CLOCK_KHZ must divide evenly into a VGA pixel clock near 25 MHz"
#endif
#define VGA_CLOCK (VGA_SYS_HZ / VGA_DIV)
#define VGA_H_FRONT 16
#define VGA_H_PULSE 96
#define VGA_H_TOTAL 800

static const scanvideo_timing_t vga_timing_640x480_60 = {
    .clock_freq = VGA_CLOCK,

    .h_active = 640,
    .v_active = 480,

    .h_front_porch = VGA_H_FRONT,
    .h_pulse = VGA_H_PULSE,
    .h_total = VGA_H_TOTAL,
    .h_sync_polarity = 1,

    .v_front_porch = 10,
    .v_pulse = 2,
    .v_total = 525,
    .v_sync_polarity = 1,

    .enable_clock = 0,
    .clock_polarity = 0,

    .enable_den = 0
};

static const scanvideo_mode_t vga_mode_640x240 = {
    .default_timing = &vga_timing_640x480_60,
    .pio_program = &video_24mhz_composable,
    .width = FB_WIDTH,
    .height = FB_HEIGHT,
    .xscale = 1,
    .yscale = 2, // every line twice: 240 -> 480
};

// 8 output pixels for every possible byte of the frame buffer
static uint16_t vga_lut[256][8] __attribute__((aligned(4)));

static void vga_build_lut(void) {
    for (int b = 0; b < 256; b++)
        for (int d = 0; d < 8; d++)
            vga_lut[b][d] = ((b >> d) & 1) ? VGA_BLACK : VGA_WHITE;
}

static fb_row_t *vga_frame;

static void vga_draw_line(scanvideo_scanline_buffer_t *buffer) {
    int line = scanvideo_scanline_number(buffer->scanline_id);
    if (line == 0 || !vga_frame)
        vga_frame = fb_latch_display(); // new frame: pick up the newest picture

    const uint8_t *row = vga_frame[line];
    uint16_t *p = (uint16_t *)buffer->data;

    // one raw run of FB_WIDTH pixels plus the required final black pixel
    *p++ = COMPOSABLE_RAW_RUN;
    *p++ = vga_lut[row[0]][0];
    *p++ = FB_WIDTH + 1 - 3;           // run length - 3
    for (int d = 1; d < 8; d++)        // rest of the first byte
        *p++ = vga_lut[row[0]][d];

    // p is now 32-bit aligned: copy 8 pixels as 4 words per byte
    uint32_t *q = (uint32_t *)p;
    for (int c = 1; c < FB_STRIDE; c++) {
        const uint32_t *src = (const uint32_t *)vga_lut[row[c]];
        *q++ = src[0];
        *q++ = src[1];
        *q++ = src[2];
        *q++ = src[3];
    }
    p = (uint16_t *)q;

    *p++ = VGA_BLACK;                  // the required last black pixel
    *p++ = COMPOSABLE_EOL_ALIGN;       // after an odd number of tokens

    buffer->data_used = ((uint32_t *)p) - buffer->data;
    assert(buffer->data_used < buffer->data_max);
    buffer->status = SCANLINE_OK;
}

static void vga_init(void) {
    vga_build_lut();
    scanvideo_setup(&vga_mode_640x240);
    scanvideo_timing_enable(true);
}

static void vga_main(void) {
    while (true) {
        scanvideo_scanline_buffer_t *buffer = scanvideo_begin_scanline_generation(true);
        vga_draw_line(buffer);
        scanvideo_end_scanline_generation(buffer);
    }
}

#endif
