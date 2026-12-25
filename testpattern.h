/*
 *
 * The MIT License (MIT)
 *
 * Test pattern input source for mac-se-video-converter
 * (https://github.com/guruthree/mac-se-video-converter, Copyright (c) 2022-2025 guruthree)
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

// Standalone input source: instead of sampling a Mac SE logic board, generate a
// moving 512x342 monochrome test pattern at the Mac's 60.15 Hz frame rate.
//
// This is a drop-in replacement for se.h. It provides the same frame buffer
// (sebuffer) that vga.h and composite.h read from, so the output side of the
// converter is completely unchanged.
//
// FRAME BUFFER CONTRACT (what any input source must produce):
//   uint8_t sebuffer[MAX_LINES][LINEBUFFER_LEN_8]   -> 342 rows x 64 bytes
//   1 bit per pixel, 8 pixels per byte
//   bit 0 (LSB) is the LEFTMOST pixel of each byte, bit 7 the rightmost
//   bit = 1 -> BLACK, bit = 0 -> WHITE   (when INVERTED_SIGNAL == 0)
//
// Nothing here uses PIO, DMA or GPIO interrupts, so the Mac input pins
// (GPIO 20/21/22), pio1 and DMA channel 6 are all free.

#ifndef TESTPATTERN_H
#define TESTPATTERN_H

#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------
// shared frame buffer definitions (identical to se.h so the outputs just work)
// ---------------------------------------------------------------------------
#define MAX_LINES 342
#define WIDTH_PIXELS 512
#define LINEBUFFER_LEN_32 (WIDTH_PIXELS/32)
#define LINEBUFFER_LEN_8 (LINEBUFFER_LEN_32*4)
#define BUFFER_LEN_32 (MAX_LINES*LINEBUFFER_LEN_32)
#define BUFFER_LEN_8 (BUFFER_LEN_32*4)
uint8_t sebuffer[MAX_LINES][LINEBUFFER_LEN_8];

// se.h exposes this; kept so anything referencing it still compiles
uint32_t last_vsync_time;

// ---------------------------------------------------------------------------
// settings
// ---------------------------------------------------------------------------
// frame period of the real Mac SE (60.15 Hz)
#define TP_FRAME_US 16625

// ball (XOR'd so it shows up over everything)
#define TP_BALL_R 22
#define TP_BALL_VX 3
#define TP_BALL_VY 2

// layout (rows)
#define TP_COUNTER_Y 5     // frame counter
#define TP_BAND1_Y0 24     // big checkerboard, scrolls left
#define TP_BAND1_Y1 55
#define TP_BAND1_SQ 8
#define TP_GRID_Y0 60      // grid / ball area
#define TP_GRID_Y1 285
#define TP_SWATCH_Y0 290   // static dither swatches
#define TP_SWATCH_Y1 325
#define TP_BAND2_Y0 330    // small checkerboard, scrolls right
#define TP_BAND2_Y1 337
#define TP_BAND2_SQ 4

#define TP_CX (WIDTH_PIXELS/2)
#define TP_CY ((TP_GRID_Y0 + TP_GRID_Y1)/2)

typedef uint8_t tp_row_t[LINEBUFFER_LEN_8];

static tp_row_t tp_static[MAX_LINES]; // parts of the pattern that never change
static tp_row_t tp_back[MAX_LINES];   // frame being drawn
static uint8_t tp_ball_halfwidth[TP_BALL_R*2 + 1];

// 5x7 digits, bit 4 = leftmost column
static const uint8_t tp_digits[10][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 0
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 1
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, // 2
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, // 3
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 4
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 5
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 6
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 7
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 8
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 9
};

// ---------------------------------------------------------------------------
// pixel helpers (black = 1)
// ---------------------------------------------------------------------------
static inline void tp_set(tp_row_t *buf, int x, int y) {
    buf[y][x >> 3] |= (uint8_t)(1u << (x & 7));
}
static inline void tp_xor(tp_row_t *buf, int x, int y) {
    buf[y][x >> 3] ^= (uint8_t)(1u << (x & 7));
}

static void tp_hline(tp_row_t *buf, int x0, int x1, int y, int step) {
    for (int x = x0; x <= x1; x += step) tp_set(buf, x, y);
}
static void tp_vline(tp_row_t *buf, int x, int y0, int y1, int step) {
    for (int y = y0; y <= y1; y += step) tp_set(buf, x, y);
}

// one row of a checkerboard; offset moves it sideways
static void tp_checker_row(uint8_t *row, int square, int offset, int phase) {
    int period = square * 2;
    offset %= period;
    if (offset < 0) offset += period;
    memset(row, 0, LINEBUFFER_LEN_8);
    for (int x = 0; x < WIDTH_PIXELS; x++) {
        if ((((x + offset) / square) + phase) & 1)
            row[x >> 3] |= (uint8_t)(1u << (x & 7));
    }
}

static void tp_draw_band(int y0, int y1, int square, int offset) {
    uint8_t rows[2][LINEBUFFER_LEN_8];
    tp_checker_row(rows[0], square, offset, 0);
    tp_checker_row(rows[1], square, offset, 1);
    for (int y = y0; y <= y1; y++) {
        memcpy(tp_back[y], rows[((y - y0) / square) & 1], LINEBUFFER_LEN_8);
        // keep the outer border intact
        tp_set(tp_back, 0, y);
        tp_set(tp_back, WIDTH_PIXELS - 1, y);
    }
}

static void tp_draw_number(tp_row_t *buf, uint32_t n, int ndigits, int x, int y, int scale) {
    for (int i = ndigits - 1; i >= 0; i--) {
        const uint8_t *g = tp_digits[n % 10];
        n /= 10;
        int gx = x + i * (6 * scale);
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (g[r] & (0x10 >> c))
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            tp_set(buf, gx + c * scale + sx, y + r * scale + sy);
    }
}

// ---------------------------------------------------------------------------
// static background: border, grid, crosshair, dither swatches
// ---------------------------------------------------------------------------
static void tp_build_static(void) {
    memset(tp_static, 0, sizeof(tp_static)); // all white

    // dotted grid every 32 px, centred on the grid area
    for (int x = 0; x < WIDTH_PIXELS; x += 32)
        tp_vline(tp_static, x, TP_GRID_Y0, TP_GRID_Y1, 2);
    for (int y = TP_CY % 32; y <= TP_GRID_Y1; y += 32)
        if (y >= TP_GRID_Y0) tp_hline(tp_static, 0, WIDTH_PIXELS - 1, y, 2);

    // solid centre crosshair
    tp_hline(tp_static, TP_CX - 40, TP_CX + 40, TP_CY, 1);
    tp_vline(tp_static, TP_CX, TP_CY - 40, TP_CY + 40, 1);

    // dither swatches, 8 blocks of 64 px:
    // white, 12.5%, 25%, 50% checker, 1px vertical lines,
    // 1px horizontal lines, 75%, black
    for (int y = TP_SWATCH_Y0; y <= TP_SWATCH_Y1; y++) {
        int r = y - TP_SWATCH_Y0;
        uint8_t pat[8] = {
            0x00,
            (r % 4 == 0) ? 0x11 : (r % 4 == 2) ? 0x44 : 0x00,
            (r % 2 == 0) ? 0x11 : 0x44,
            (r % 2 == 0) ? 0x55 : 0xAA,
            0x55,
            (r % 2 == 0) ? 0xFF : 0x00,
            (uint8_t)~((r % 2 == 0) ? 0x11 : 0x44),
            0xFF,
        };
        for (int b = 0; b < LINEBUFFER_LEN_8; b++)
            tp_static[y][b] = pat[b / 8];
    }

    // 1 px border around the whole 512x342 frame (checks for cropping)
    tp_hline(tp_static, 0, WIDTH_PIXELS - 1, 0, 1);
    tp_hline(tp_static, 0, WIDTH_PIXELS - 1, MAX_LINES - 1, 1);
    tp_vline(tp_static, 0, 0, MAX_LINES - 1, 1);
    tp_vline(tp_static, WIDTH_PIXELS - 1, 0, MAX_LINES - 1, 1);

    // ball shape: half-width of each row of a filled circle
    for (int dy = -TP_BALL_R; dy <= TP_BALL_R; dy++) {
        int w = 0;
        while ((w + 1) * (w + 1) + dy * dy <= TP_BALL_R * TP_BALL_R) w++;
        tp_ball_halfwidth[dy + TP_BALL_R] = (uint8_t)w;
    }
}

// ---------------------------------------------------------------------------
// one frame
// ---------------------------------------------------------------------------
static int tp_ball_x = TP_CX, tp_ball_y = TP_CY;
static int tp_ball_dx = TP_BALL_VX, tp_ball_dy = TP_BALL_VY;

static void tp_render_frame(uint32_t frame) {
    memcpy(tp_back, tp_static, sizeof(tp_back));

    // frame counter, top left
    tp_draw_number(tp_back, frame % 1000000, 6, 6, TP_COUNTER_Y, 2);

    // scrolling checkerboards
    tp_draw_band(TP_BAND1_Y0, TP_BAND1_Y1, TP_BAND1_SQ, (int)(frame % (TP_BAND1_SQ * 2)));
    tp_draw_band(TP_BAND2_Y0, TP_BAND2_Y1, TP_BAND2_SQ, -2 * (int)(frame % (TP_BAND2_SQ * 2)));

    // bouncing ball inside the grid area
    tp_ball_x += tp_ball_dx;
    tp_ball_y += tp_ball_dy;
    if (tp_ball_x - TP_BALL_R < 2 || tp_ball_x + TP_BALL_R > WIDTH_PIXELS - 3) {
        tp_ball_dx = -tp_ball_dx;
        tp_ball_x += 2 * tp_ball_dx;
    }
    if (tp_ball_y - TP_BALL_R < TP_GRID_Y0 + 1 || tp_ball_y + TP_BALL_R > TP_GRID_Y1 - 1) {
        tp_ball_dy = -tp_ball_dy;
        tp_ball_y += 2 * tp_ball_dy;
    }
    for (int dy = -TP_BALL_R; dy <= TP_BALL_R; dy++) {
        int w = tp_ball_halfwidth[dy + TP_BALL_R];
        for (int x = tp_ball_x - w; x <= tp_ball_x + w; x++)
            tp_xor(tp_back, x, tp_ball_y + dy);
    }

    // vertical line sweeping across the whole picture, 1 px per frame
    int sx = (int)(frame % (WIDTH_PIXELS - 2)) + 1;
    for (int y = 1; y < MAX_LINES - 1; y++) tp_xor(tp_back, sx, y);
}

// copy the finished frame to the buffer the output core reads.
// done in one quick burst so tearing is about the same as with real Mac input
static void tp_present(void) {
#if INVERTED_SIGNAL == 1
    // the outputs will invert again, so pre-invert to keep the pattern correct
    uint32_t *dst = (uint32_t *)sebuffer;
    const uint32_t *src = (const uint32_t *)tp_back;
    for (int i = 0; i < BUFFER_LEN_32; i++) dst[i] = ~src[i];
#else
    memcpy(sebuffer, tp_back, sizeof(sebuffer));
#endif
}

// ---------------------------------------------------------------------------
// entry points, called from mac.c in place of se_init()/se_main()
// ---------------------------------------------------------------------------
#ifndef TESTPATTERN_HOST_TEST
void testpattern_init() {
    tp_build_static();
    tp_render_frame(0);
    tp_present();
    last_vsync_time = to_ms_since_boot(get_absolute_time());
}

void testpattern_main() {
    uint32_t frame = 1;
    absolute_time_t next = delayed_by_us(get_absolute_time(), TP_FRAME_US);
    while (1) {
        tp_render_frame(frame);
        sleep_until(next);
        next = delayed_by_us(next, TP_FRAME_US);
        tp_present();
        last_vsync_time = to_ms_since_boot(get_absolute_time());

        // heartbeat LED, toggles about twice a second
        if ((frame % 30) == 0)
            gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);
        frame++;
    }
}
#endif

#endif // TESTPATTERN_H
