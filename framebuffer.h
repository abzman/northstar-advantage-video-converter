/*
 * nsa-video-converter: frame buffers shared between the input (core 0) and
 * the VGA output (core 1), plus small drawing helpers and a 5x7 font.
 * MIT licence, see LICENSE.
 *
 * FRAME BUFFER FORMAT (what every input source produces):
 *   FB_HEIGHT rows of FB_STRIDE bytes, 1 bit per pixel
 *   bit 0 (LSB) of each byte is the LEFTMOST of its 8 pixels
 *   bit = 1 -> BLACK, bit = 0 -> WHITE
 *
 * Triple buffering: the input writes one buffer, one holds the newest
 * finished frame, and the VGA output shows the third. The output only
 * switches buffers at the start of its own frame, so there is no tearing
 * even though input and output frame rates differ slightly.
 */

#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define FB_WIDTH NSA_WIDTH
#define FB_HEIGHT NSA_HEIGHT
#define FB_STRIDE (FB_WIDTH / 8)
#define FB_WORDS_PER_LINE (FB_WIDTH / 32)
#define FB_WORDS (FB_HEIGHT * FB_WORDS_PER_LINE)

typedef uint8_t fb_row_t[FB_STRIDE];

static fb_row_t fb_bufs[3][FB_HEIGHT] __attribute__((aligned(4)));
static volatile uint8_t fb_write_idx = 0, fb_ready_idx = 1, fb_display_idx = 2;
static volatile bool fb_new_ready = false;
static critical_section_t fb_lock;

static void fb_init(void) {
    critical_section_init(&fb_lock);
    memset(fb_bufs, 0xFF, sizeof(fb_bufs)); // black
}

// the buffer the input should draw/capture into now
static inline fb_row_t *fb_write_buffer(void) {
    return fb_bufs[fb_write_idx];
}

// input: the write buffer is a complete frame, publish it
static void fb_present(void) {
    critical_section_enter_blocking(&fb_lock);
    uint8_t t = fb_ready_idx;
    fb_ready_idx = fb_write_idx;
    fb_write_idx = t;
    fb_new_ready = true;
    critical_section_exit(&fb_lock);
}

// output: call once at the start of each output frame, returns the frame to show
static fb_row_t *fb_latch_display(void) {
    critical_section_enter_blocking(&fb_lock);
    if (fb_new_ready) {
        uint8_t t = fb_display_idx;
        fb_display_idx = fb_ready_idx;
        fb_ready_idx = t;
        fb_new_ready = false;
    }
    fb_row_t *b = fb_bufs[fb_display_idx];
    critical_section_exit(&fb_lock);
    return b;
}

// ---------------------------------------------------------------------------
// pixel helpers (black = 1)
// ---------------------------------------------------------------------------
static inline void fb_set(fb_row_t *b, int x, int y) {
    if ((unsigned)x < FB_WIDTH && (unsigned)y < FB_HEIGHT)
        b[y][x >> 3] |= (uint8_t)(1u << (x & 7));
}
static inline void fb_xor(fb_row_t *b, int x, int y) {
    if ((unsigned)x < FB_WIDTH && (unsigned)y < FB_HEIGHT)
        b[y][x >> 3] ^= (uint8_t)(1u << (x & 7));
}
static void fb_hline(fb_row_t *b, int x0, int x1, int y, int step) {
    for (int x = x0; x <= x1; x += step) fb_set(b, x, y);
}
static void fb_vline(fb_row_t *b, int x, int y0, int y1, int step) {
    for (int y = y0; y <= y1; y += step) fb_set(b, x, y);
}

// ---------------------------------------------------------------------------
// 5x7 font (bit 4 = leftmost column)
// ---------------------------------------------------------------------------
static const char fb_font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.:-/=%()_+";
static const uint8_t fb_font[][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // space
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
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // A
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // B
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // C
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, // D
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // E
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // F
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // G
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // H
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // I
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // J
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // K
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // L
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, // M
    {0x11,0x11,0x19,0x15,0x13,0x11,0x11}, // N
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // O
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // P
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // Q
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // R
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, // S
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // T
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // U
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // V
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, // W
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // X
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, // Y
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // Z
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, // .
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, // :
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // -
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10}, // /
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, // =
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, // %
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, // (
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, // )
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, // _
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, // +
};
#define FB_FONT_COUNT (sizeof(fb_font) / sizeof(fb_font[0]))

// the same font, pre-shifted into byte form for fast drawing in 8 px cells
// (bit 0 = leftmost pixel, 1 px gap on the left)
static uint8_t fb_font_bytes[FB_FONT_COUNT][7];

static void fb_font_init(void) {
    for (unsigned g = 0; g < FB_FONT_COUNT; g++)
        for (int r = 0; r < 7; r++) {
            uint8_t v = 0;
            for (int c = 0; c < 5; c++)
                if (fb_font[g][r] & (0x10 >> c)) v |= (uint8_t)(1u << (1 + c));
            fb_font_bytes[g][r] = v;
        }
}

static int fb_glyph(char ch) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    const char *p = strchr(fb_font_chars, ch);
    return (p && ch) ? (int)(p - fb_font_chars) : 0;
}

// fast text in 8x9 cells: column/row in character cells, black text on white
#define FB_TEXT_COLS (FB_WIDTH / 8)
#define FB_TEXT_ROW_H 9
static void fb_text_cells(fb_row_t *b, int col, int y, const char *s) {
    for (; *s && col < FB_TEXT_COLS; s++, col++) {
        const uint8_t *g = fb_font_bytes[fb_glyph(*s)];
        if (y >= 0 && y < FB_HEIGHT) b[y][col] = 0;
        for (int r = 0; r < 7; r++)
            if (y + 1 + r >= 0 && y + 1 + r < FB_HEIGHT) b[y + 1 + r][col] = g[r];
        if (y + 8 >= 0 && y + 8 < FB_HEIGHT) b[y + 8][col] = 0;
    }
}

// a full-width white text bar
static void fb_text_bar(fb_row_t *b, int y, const char *s) {
    for (int r = 0; r < FB_TEXT_ROW_H; r++)
        if (y + r >= 0 && y + r < FB_HEIGHT) memset(b[y + r], 0, FB_STRIDE);
    fb_text_cells(b, 0, y, s);
}

// text at any pixel position, optional scale, black pixels only
static void fb_text(fb_row_t *b, int x, int y, const char *s, int scale) {
    for (; *s; s++, x += 6 * scale) {
        const uint8_t *g = fb_font[fb_glyph(*s)];
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (g[r] & (0x10 >> c))
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            fb_set(b, x + c * scale + sx, y + r * scale + sy);
    }
}

#endif
