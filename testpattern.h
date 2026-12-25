/*
 * nsa-video-converter: built-in moving test pattern (INPUT_MODE 0), for
 * checking the VGA side without the North Star Advantage connected.
 * MIT licence, see LICENSE.
 */

#ifndef TESTPATTERN_H
#define TESTPATTERN_H

#define TP_FRAME_US 16667                     // 60 Hz

#define TP_BALL_R 18                          // horizontal radius
#define TP_BALL_RY (TP_BALL_R / 2)            // lines are shown twice, so half as tall
#define TP_BAND1_Y0 16                        // checkerboard, scrolls left
#define TP_BAND1_Y1 31
#define TP_BAND1_SQ 8
#define TP_GRID_Y0 36                         // grid / ball area
#define TP_GRID_Y1 (FB_HEIGHT - 50)
#define TP_SWATCH_Y0 (FB_HEIGHT - 46)         // dither swatches
#define TP_SWATCH_Y1 (FB_HEIGHT - 21)
#define TP_BAND2_Y0 (FB_HEIGHT - 16)          // small checkerboard, scrolls right
#define TP_BAND2_Y1 (FB_HEIGHT - 9)
#define TP_BAND2_SQ 4
#define TP_CX (FB_WIDTH / 2)
#define TP_CY ((TP_GRID_Y0 + TP_GRID_Y1) / 2)

static fb_row_t tp_static[FB_HEIGHT];
static uint8_t tp_ball_hw[TP_BALL_RY * 2 + 1];
static int tp_bx = TP_CX, tp_by = TP_CY, tp_dx = 3, tp_dy = 2;

static void tp_checker_row(uint8_t *row, int sq, int offset, int phase) {
    int period = sq * 2;
    offset %= period;
    if (offset < 0) offset += period;
    memset(row, 0, FB_STRIDE);
    for (int x = 0; x < FB_WIDTH; x++)
        if ((((x + offset) / sq) + phase) & 1) row[x >> 3] |= (uint8_t)(1u << (x & 7));
}

static void tp_band(fb_row_t *b, int y0, int y1, int sq, int offset) {
    uint8_t rows[2][FB_STRIDE];
    tp_checker_row(rows[0], sq, offset, 0);
    tp_checker_row(rows[1], sq, offset, 1);
    for (int y = y0; y <= y1; y++) {
        memcpy(b[y], rows[((y - y0) / sq) & 1], FB_STRIDE);
        fb_set(b, 0, y);
        fb_set(b, FB_WIDTH - 1, y);
    }
}

static void tp_build_static(void) {
    fb_row_t *b = tp_static;
    memset(tp_static, 0, sizeof(tp_static));

    for (int x = 0; x < FB_WIDTH; x += 32) fb_vline(b, x, TP_GRID_Y0, TP_GRID_Y1, 2);
    for (int y = TP_CY % 32; y <= TP_GRID_Y1; y += 32)
        if (y >= TP_GRID_Y0) fb_hline(b, 0, FB_WIDTH - 1, y, 2);
    fb_hline(b, TP_CX - 40, TP_CX + 40, TP_CY, 1);
    fb_vline(b, TP_CX, TP_CY - 40, TP_CY + 40, 1);

    // white, 12.5%, 25%, 50%, 1px vertical lines, 1px horizontal lines, 75%, black
    int sw = FB_STRIDE / 8;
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
        for (int c = 0; c < FB_STRIDE; c++) b[y][c] = pat[c / sw < 8 ? c / sw : 7];
    }

    fb_hline(b, 0, FB_WIDTH - 1, 0, 1);
    fb_hline(b, 0, FB_WIDTH - 1, FB_HEIGHT - 1, 1);
    fb_vline(b, 0, 0, FB_HEIGHT - 1, 1);
    fb_vline(b, FB_WIDTH - 1, 0, FB_HEIGHT - 1, 1);

    fb_text(b, FB_WIDTH - 6 * 20 - 6, 4, "TEST PATTERN 640X240", 1);

    for (int dy = -TP_BALL_RY; dy <= TP_BALL_RY; dy++) {
        int w = 0;
        while ((w + 1) * (w + 1) * TP_BALL_RY * TP_BALL_RY + dy * dy * TP_BALL_R * TP_BALL_R
               <= TP_BALL_R * TP_BALL_R * TP_BALL_RY * TP_BALL_RY) w++;
        tp_ball_hw[dy + TP_BALL_RY] = (uint8_t)w;
    }
}

static void tp_render(fb_row_t *b, uint32_t frame) {
    memcpy(b, tp_static, sizeof(tp_static));

    char num[8];
    uint32_t n = frame % 1000000;
    for (int i = 5; i >= 0; i--) { num[i] = (char)('0' + n % 10); n /= 10; }
    num[6] = 0;
    fb_text(b, 4, 4, num, 1);

    tp_band(b, TP_BAND1_Y0, TP_BAND1_Y1, TP_BAND1_SQ, (int)(frame % (TP_BAND1_SQ * 2)));
    tp_band(b, TP_BAND2_Y0, TP_BAND2_Y1, TP_BAND2_SQ, -2 * (int)(frame % (TP_BAND2_SQ * 2)));

    tp_bx += tp_dx;
    tp_by += tp_dy;
    if (tp_bx - TP_BALL_R < 2 || tp_bx + TP_BALL_R > FB_WIDTH - 3) { tp_dx = -tp_dx; tp_bx += 2 * tp_dx; }
    if (tp_by - TP_BALL_RY < TP_GRID_Y0 + 1 || tp_by + TP_BALL_RY > TP_GRID_Y1 - 1) { tp_dy = -tp_dy; tp_by += 2 * tp_dy; }
    for (int dy = -TP_BALL_RY; dy <= TP_BALL_RY; dy++) {
        int w = tp_ball_hw[dy + TP_BALL_RY];
        for (int x = tp_bx - w; x <= tp_bx + w; x++) fb_xor(b, x, tp_by + dy);
    }

    int sx = (int)(frame % (FB_WIDTH - 2)) + 1;
    for (int y = 1; y < FB_HEIGHT - 1; y++) fb_xor(b, sx, y);
}

#ifndef HOST_TEST
static void tp_init(void) {
    tp_build_static();
}

static void tp_main(void) {
    uint32_t frame = 0;
    absolute_time_t next = get_absolute_time();
    while (1) {
        tp_render(fb_write_buffer(), frame);
        fb_present();
        if ((frame % 30) == 0) gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);
        frame++;
        next = delayed_by_us(next, TP_FRAME_US);
        sleep_until(next);
    }
}
#endif

#endif
