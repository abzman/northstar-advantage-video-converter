/*
 * nsa-video-converter: capture video from a North Star Advantage
 * MIT licence, see LICENSE. Capture approach (PIO + DMA, sync on the
 * GPIO interrupt) follows mac-se-video-converter's se.h by guruthree.
 *
 * How it works
 *  - A PIO state machine (pio1, SM0) waits for VSYNC to end, then for every
 *    HSYNC leading edge waits NSA_H_START_DOTS and samples NSA_WIDTH pixels
 *    at the Advantage's dot clock (it runs at 4x the dot clock).
 *  - DMA channel 6 throws away the first NSA_V_START_LINES lines, then chains
 *    to channel 7 which stores the next NSA_HEIGHT lines in the frame buffer.
 *  - A GPIO interrupt on both edges of HSYNC and VSYNC measures the signal.
 *    At each VSYNC it publishes the finished frame, recalculates the dot
 *    clock from the measured line frequency, and restarts the capture.
 *  - The main loop prepares the diagnostics text and shows "no signal".
 */

#ifndef NSA_INPUT_H
#define NSA_INPUT_H

#include <stdio.h>
#include <math.h>
#include <limits.h>

bi_decl(bi_1pin_with_name(NSA_VIDEO_PIN, "NSA video in"));
bi_decl(bi_1pin_with_name(NSA_HSYNC_PIN, "NSA HSYNC in"));
bi_decl(bi_1pin_with_name(NSA_VSYNC_PIN, "NSA VSYNC in"));

#if (NSA_HSYNC_PIN != NSA_VIDEO_PIN + 1) || (NSA_VSYNC_PIN != NSA_VIDEO_PIN + 2)
#error "NSA_VIDEO_PIN, NSA_HSYNC_PIN and NSA_VSYNC_PIN must be consecutive GPIOs"
#endif
#if (NSA_WIDTH % 32) != 0
#error "NSA_WIDTH must be a multiple of 32"
#endif

// Exact mode: the system clock is a whole multiple of a fixed dot clock, so
// the state machine runs at the full system clock with a whole number of
// cycles per pixel. Otherwise it runs at 4x the dot clock via a fractional divider.
#define NSA_SYS_HZ (SYS_CLOCK_KHZ * 1000)
#if NSA_H_TOTAL_DOTS == 0 && (NSA_SYS_HZ % NSA_DOT_CLOCK_HZ) == 0 && \
    (NSA_SYS_HZ / NSA_DOT_CLOCK_HZ) >= 4 && (NSA_SYS_HZ / NSA_DOT_CLOCK_HZ) <= 64
#define NSA_EXACT 1
#define NSA_CYCLES_PER_DOT (NSA_SYS_HZ / NSA_DOT_CLOCK_HZ)
#else
#define NSA_EXACT 0
#define NSA_CYCLES_PER_DOT 4
#endif

// DMA channels 0-2 are used by scanvideo on the other core
#define NSA_DMA_SKIP 6
#define NSA_DMA_CAP 7

// raw GPIO edges that mean "sync starts" / "sync ends"
#define NSA_HS_START_EDGE (NSA_HSYNC_ACTIVE_HIGH ? GPIO_IRQ_EDGE_RISE : GPIO_IRQ_EDGE_FALL)
#define NSA_HS_END_EDGE   (NSA_HSYNC_ACTIVE_HIGH ? GPIO_IRQ_EDGE_FALL : GPIO_IRQ_EDGE_RISE)
#define NSA_VS_START_EDGE (NSA_VSYNC_ACTIVE_HIGH ? GPIO_IRQ_EDGE_RISE : GPIO_IRQ_EDGE_FALL)
#define NSA_VS_END_EDGE   (NSA_VSYNC_ACTIVE_HIGH ? GPIO_IRQ_EDGE_FALL : GPIO_IRQ_EDGE_RISE)

static PIO nsa_pio;
static uint nsa_sm;
static uint nsa_offset;
static uint32_t nsa_dummy_word __attribute__((unused));

// ---- interrupt-side state ----
static volatile uint32_t nsa_hs_count;      // HSYNC pulses since the last VSYNC
static volatile uint32_t nsa_hs_total;      // HSYNC pulses since boot
static uint32_t nsa_hs_start_us;
static uint32_t nsa_hs_width_sum, nsa_hs_width_n;
static volatile bool nsa_in_vsync;
static uint32_t nsa_vs_start_us, nsa_vs_prev_us;
static bool nsa_vs_prev_valid;
static uint32_t nsa_vs_lines_acc;
static volatile uint32_t nsa_last_vsync_ms;
static volatile bool nsa_capturing;

// ---- measurements ----
static volatile float nsa_line_hz;          // smoothed HSYNC frequency
static volatile float nsa_frame_hz;
static volatile float nsa_dot_hz = NSA_DOT_CLOCK_HZ;
static volatile float nsa_hs_width_us, nsa_vs_width_us;
static volatile uint32_t nsa_lines_per_frame, nsa_vs_lines, nsa_captured_lines;
static volatile uint32_t nsa_frames;
static volatile int32_t nsa_phase_cycles;   // extra sampling delay set by the phase sweep

// ---- diagnostics text, prepared in the main loop as glyph numbers ----
#define NSA_OVERLAY_ROWS 3
#define NSA_OVERLAY_Y (FB_HEIGHT - NSA_OVERLAY_ROWS * FB_TEXT_ROW_H)
static uint8_t nsa_overlay[NSA_OVERLAY_ROWS][FB_TEXT_COLS];

// ---------------------------------------------------------------------------
// the PIO program, assembled here so the sync polarities can be chosen
// (pin numbers are relative to the IN base: 0 VIDEO, 1 HSYNC, 2 VSYNC)
// ---------------------------------------------------------------------------
#define NSA_PROG_START 0
#define NSA_PROG_WRAP_TARGET 2
#define NSA_PROG_WRAP 8
static uint16_t nsa_program_instructions[9];
static struct pio_program nsa_program = {
    .instructions = nsa_program_instructions,
    .length = 9,
    .origin = -1,
};

static void nsa_build_program(void) {
    // pin level while each sync pulse is active
    const bool hs_act = NSA_HSYNC_ACTIVE_HIGH ? true : false;
    const bool vs_act = NSA_VSYNC_ACTIVE_HIGH ? true : false;
    uint16_t *p = nsa_program_instructions;
    p[0] = pio_encode_wait_pin(vs_act, 2);              // start: in vertical sync
    p[1] = pio_encode_wait_pin(!vs_act, 2);             // vertical sync over
    p[2] = pio_encode_wait_pin(!hs_act, 1);             // wrap target
    p[3] = pio_encode_wait_pin(hs_act, 1);              // HSYNC leading edge
    p[4] = pio_encode_mov(pio_x, pio_y);
    p[5] = pio_encode_jmp_x_dec(5);                     // delay: 1 cycle per loop
    p[6] = pio_encode_mov(pio_x, pio_osr);
    // NSA_CYCLES_PER_DOT cycles per pixel, split over the two instructions
    const uint d1 = (NSA_CYCLES_PER_DOT - 2) / 2;
    const uint d2 = NSA_CYCLES_PER_DOT - 2 - d1;
    p[7] = pio_encode_in(pio_pins, 1) | pio_encode_delay(d1);  // sample a pixel
    p[8] = pio_encode_jmp_x_dec(7) | pio_encode_delay(d2);     // wrap
}

// ---------------------------------------------------------------------------
// diagnostics overlay (drawn from the interrupt: glyphs already looked up)
// ---------------------------------------------------------------------------
static void nsa_draw_overlay(fb_row_t *b) {
    for (int r = 0; r < NSA_OVERLAY_ROWS; r++) {
        int y = NSA_OVERLAY_Y + r * FB_TEXT_ROW_H;
        for (int c = 0; c < FB_TEXT_COLS; c++) {
            const uint8_t *g = fb_font_bytes[nsa_overlay[r][c]];
            b[y][c] = 0;
            for (int i = 0; i < 7; i++) b[y + 1 + i][c] = g[i];
            b[y + 8][c] = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// capture control
// ---------------------------------------------------------------------------
static void nsa_stop_capture(void) {
    pio_sm_set_enabled(nsa_pio, nsa_sm, false);
    // abort the skip channel first: aborting it can still trigger its chain
    dma_channel_abort(NSA_DMA_SKIP);
    dma_channel_abort(NSA_DMA_CAP);
    nsa_capturing = false;
}

static void nsa_start_capture(void) {
    pio_sm_set_enabled(nsa_pio, nsa_sm, false);
    pio_sm_clear_fifos(nsa_pio, nsa_sm);
    pio_sm_restart(nsa_pio, nsa_sm);

#if NSA_EXACT
    float div = 1.0f;   // whole number of system clocks per pixel
#else
    // 4 PIO cycles per Advantage pixel
    float div = (float)clock_get_hz(clk_sys) / (4.0f * nsa_dot_hz);
    if (div < 1.0f) div = 1.0f;
#endif
    pio_sm_set_clkdiv(nsa_pio, nsa_sm, div);
    pio_sm_clkdiv_restart(nsa_pio, nsa_sm);

    // first sample in the middle of the first pixel: the loop overhead after
    // the HSYNC edge is about 4 cycles
    int32_t delay = (int32_t)((float)NSA_CYCLES_PER_DOT * (NSA_H_START_DOTS + 0.5f) + 0.5f) - 4
                    + nsa_phase_cycles;
    if (delay < 0) delay = 0;
    pio_sm_put(nsa_pio, nsa_sm, (uint32_t)delay);
    pio_sm_exec(nsa_pio, nsa_sm, pio_encode_pull(false, true));
    pio_sm_exec(nsa_pio, nsa_sm, pio_encode_mov(pio_y, pio_osr));
    pio_sm_put(nsa_pio, nsa_sm, FB_WIDTH - 1);
    pio_sm_exec(nsa_pio, nsa_sm, pio_encode_pull(false, true));
    pio_sm_exec(nsa_pio, nsa_sm, pio_encode_jmp(nsa_offset + NSA_PROG_START));

    // DMA: visible lines go into the write buffer
    dma_channel_config cc = dma_channel_get_default_config(NSA_DMA_CAP);
    channel_config_set_transfer_data_size(&cc, DMA_SIZE_32);
    channel_config_set_read_increment(&cc, false);
    channel_config_set_write_increment(&cc, true);
    channel_config_set_dreq(&cc, pio_get_dreq(nsa_pio, nsa_sm, false));
    dma_channel_configure(NSA_DMA_CAP, &cc, fb_write_buffer(),
                          &nsa_pio->rxf[nsa_sm], FB_WORDS, false);

#if NSA_V_START_LINES > 0
    // DMA: lines above the picture are thrown away, then chain to the capture
    dma_channel_config sc = dma_channel_get_default_config(NSA_DMA_SKIP);
    channel_config_set_transfer_data_size(&sc, DMA_SIZE_32);
    channel_config_set_read_increment(&sc, false);
    channel_config_set_write_increment(&sc, false);
    channel_config_set_dreq(&sc, pio_get_dreq(nsa_pio, nsa_sm, false));
    channel_config_set_chain_to(&sc, NSA_DMA_CAP);
    dma_channel_configure(NSA_DMA_SKIP, &sc, &nsa_dummy_word, &nsa_pio->rxf[nsa_sm],
                          NSA_V_START_LINES * FB_WORDS_PER_LINE, true);
#else
    dma_channel_start(NSA_DMA_CAP);
#endif

    pio_sm_set_enabled(nsa_pio, nsa_sm, true);
    nsa_capturing = true;
}

// start of VSYNC: finish the frame just captured, measure, start the next one
static void __time_critical_func(nsa_vsync_start)(uint32_t now) {
    nsa_in_vsync = true;
    nsa_vs_lines_acc = 0;
    nsa_vs_start_us = now;
    nsa_last_vsync_ms = to_ms_since_boot(get_absolute_time());

    // frame and line frequency
    uint32_t lines = nsa_hs_count;
    nsa_hs_count = 0;
    if (nsa_vs_prev_valid) {
        uint32_t frame_us = now - nsa_vs_prev_us;
        if (frame_us > 8000 && frame_us < 50000 && lines > 50 && lines < 3000) {
            float line_hz = (float)lines * 1e6f / (float)frame_us;
            nsa_line_hz = (nsa_line_hz > 0.0f && fabsf(line_hz - nsa_line_hz) < 0.02f * nsa_line_hz)
                          ? nsa_line_hz * 0.9f + line_hz * 0.1f : line_hz;
            nsa_frame_hz = 1e6f / (float)frame_us;
            nsa_lines_per_frame = lines;
#if NSA_H_TOTAL_DOTS > 0
            nsa_dot_hz = (float)NSA_H_TOTAL_DOTS * nsa_line_hz;
#endif
        }
    }
    nsa_vs_prev_us = now;
    nsa_vs_prev_valid = true;
    if (nsa_hs_width_n) {
        nsa_hs_width_us = (float)nsa_hs_width_sum / (float)nsa_hs_width_n;
        nsa_hs_width_sum = nsa_hs_width_n = 0;
    }

    // finish the frame that was being captured and publish it
    if (nsa_capturing) {
        uint32_t remaining = dma_channel_hw_addr(NSA_DMA_CAP)->transfer_count;
        nsa_captured_lines = (FB_WORDS - remaining) / FB_WORDS_PER_LINE;
        nsa_stop_capture();
#if NSA_DEBUG_OVERLAY
        nsa_draw_overlay(fb_write_buffer());
#endif
        fb_present();
        nsa_frames++;
        if ((nsa_frames % 30) == 0)
            gpio_put(PICO_DEFAULT_LED_PIN, led_status = !led_status);
    }

    nsa_start_capture();
}

static void __isr __time_critical_func(nsa_gpio_callback)(uint gpio, uint32_t events) {
    uint32_t now = time_us_32();
    if (gpio == NSA_HSYNC_PIN) {
        if (events & NSA_HS_START_EDGE) {
            nsa_hs_count++;
            nsa_hs_total++;
            nsa_hs_start_us = now;
            if (nsa_in_vsync) nsa_vs_lines_acc++;
        }
        if ((events & NSA_HS_END_EDGE) && !(events & NSA_HS_START_EDGE)) {
            nsa_hs_width_sum += now - nsa_hs_start_us;
            nsa_hs_width_n++;
        }
    } else if (gpio == NSA_VSYNC_PIN) {
        if (events & NSA_VS_START_EDGE) {
            nsa_vsync_start(now);
        } else if ((events & NSA_VS_END_EDGE) && nsa_in_vsync) {
            nsa_in_vsync = false;
            nsa_vs_width_us = (float)(now - nsa_vs_start_us);
            nsa_vs_lines = nsa_vs_lines_acc;
        }
    }
}

// ---------------------------------------------------------------------------
// setup
// ---------------------------------------------------------------------------
static void nsa_init(void) {
    fb_font_init();
    memset(nsa_overlay, 0, sizeof(nsa_overlay));

    nsa_build_program();
    nsa_pio = pio1;
    nsa_sm = 0;
    nsa_offset = pio_add_program(nsa_pio, &nsa_program);

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, nsa_offset + NSA_PROG_WRAP_TARGET, nsa_offset + NSA_PROG_WRAP);
    sm_config_set_in_pins(&c, NSA_VIDEO_PIN);
    sm_config_set_in_shift(&c, true, true, 32);  // shift right, autopush every 32 pixels
    for (uint i = 0; i < 3; i++) {
        pio_gpio_init(nsa_pio, NSA_VIDEO_PIN + i);
        gpio_disable_pulls(NSA_VIDEO_PIN + i);
    }
    pio_sm_set_consecutive_pindirs(nsa_pio, nsa_sm, NSA_VIDEO_PIN, 3, false);
    pio_sm_init(nsa_pio, nsa_sm, nsa_offset + NSA_PROG_START, &c);

    // the frame buffer wants 1 = dark
#if NSA_VIDEO_HIGH_IS_LIGHT
    gpio_set_inover(NSA_VIDEO_PIN, GPIO_OVERRIDE_INVERT);
#endif

    dma_channel_claim(NSA_DMA_SKIP);
    dma_channel_claim(NSA_DMA_CAP);

    nsa_last_vsync_ms = to_ms_since_boot(get_absolute_time()) - 10 * NSA_SIGNAL_TIMEOUT_MS;

    gpio_set_irq_enabled_with_callback(NSA_HSYNC_PIN, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL,
                                       true, &nsa_gpio_callback);
    gpio_set_irq_enabled(NSA_VSYNC_PIN, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
}

// ---------------------------------------------------------------------------
// main loop: diagnostics text, picture extent, "no signal" screen
// ---------------------------------------------------------------------------
static void nsa_set_overlay_row(int row, const char *s) {
    int c = 0;
    for (; s[c] && c < FB_TEXT_COLS; c++) nsa_overlay[row][c] = (uint8_t)fb_glyph(s[c]);
    for (; c < FB_TEXT_COLS; c++) nsa_overlay[row][c] = 0;
}

// where in the last shown frame is anything light? (ignores the overlay rows)
static void nsa_find_extent(int *x0, int *x1, int *y0, int *y1) {
    fb_row_t *b = fb_bufs[fb_display_idx];
    uint32_t cols[FB_WORDS_PER_LINE] = {0};
    int rows = NSA_DEBUG_OVERLAY ? NSA_OVERLAY_Y : FB_HEIGHT;
    *y0 = -1; *y1 = -1;
    for (int y = 0; y < rows; y++) {
        const uint32_t *w = (const uint32_t *)b[y];
        uint32_t any = 0;
        for (int i = 0; i < FB_WORDS_PER_LINE; i++) {
            uint32_t light = ~w[i];
            cols[i] |= light;
            any |= light;
        }
        if (any) {
            if (*y0 < 0) *y0 = y;
            *y1 = y;
        }
    }
    *x0 = -1; *x1 = -1;
    for (int i = 0; i < FB_WORDS_PER_LINE; i++)
        if (cols[i]) { *x0 = i * 32 + __builtin_ctz(cols[i]); break; }
    for (int i = FB_WORDS_PER_LINE - 1; i >= 0; i--)
        if (cols[i]) { *x1 = i * 32 + 31 - __builtin_clz(cols[i]); break; }
}

#if NSA_DEBUG_OVERLAY
// pixels that changed since the last check (overlay rows excluded):
// on a still screen anything above zero, besides a blinking cursor, is jitter
static fb_row_t nsa_prev_frame[FB_HEIGHT] __attribute__((aligned(4)));
static uint32_t nsa_count_changes(void) {
    fb_row_t *b = fb_bufs[fb_display_idx];
    uint32_t n = 0;
    for (int y = 0; y < NSA_OVERLAY_Y; y++) {
        const uint32_t *w = (const uint32_t *)b[y];
        uint32_t *p = (uint32_t *)nsa_prev_frame[y];
        for (int i = 0; i < FB_WORDS_PER_LINE; i++) {
            n += (uint32_t)__builtin_popcount(w[i] ^ p[i]);
            p[i] = w[i];
        }
    }
    return n;
}
#endif

#if NSA_PHASE_SWEEP && NSA_DEBUG_OVERLAY
#define NSA_SWEEP_STEPS NSA_CYCLES_PER_DOT
#define NSA_SWEEP_TICKS 30      // 100 ms ticks per step: 3 s
#define NSA_SWEEP_SETTLE 3      // ignore the first ticks after a change
static uint32_t nsa_sweep_sum[NSA_SWEEP_STEPS], nsa_sweep_n[NSA_SWEEP_STEPS];
static int nsa_sweep_step, nsa_sweep_tick;

// centre of the longest (circular) run of steps at the lowest flicker
static int nsa_sweep_best(uint32_t *avg) {
    uint32_t lo = UINT32_MAX;
    for (int i = 0; i < NSA_SWEEP_STEPS; i++)
        if (nsa_sweep_n[i] && avg[i] < lo) lo = avg[i];
    if (lo == UINT32_MAX) return -1;
    uint32_t lim = lo + lo / 4 + 1;
    int best_len = 0, best_start = 0;
    for (int s = 0; s < NSA_SWEEP_STEPS; s++) {
        int len = 0;
        while (len < NSA_SWEEP_STEPS) {
            int i = (s + len) % NSA_SWEEP_STEPS;
            if (!nsa_sweep_n[i] || avg[i] > lim) break;
            len++;
        }
        if (len > best_len) { best_len = len; best_start = s; }
    }
    return (best_start + (best_len - 1) / 2) % NSA_SWEEP_STEPS;
}
#endif

static void nsa_main(void) {
    char s[FB_TEXT_COLS + 32];
    uint32_t hs_prev = nsa_hs_total, t_prev = to_ms_since_boot(get_absolute_time());
    uint32_t hs_rate = 0;

    while (1) {
        sleep_ms(100);
        uint32_t now = to_ms_since_boot(get_absolute_time());

        // HSYNC rate on its own, so it shows even without VSYNC
        uint32_t hs_now = nsa_hs_total;
        if (now != t_prev) hs_rate = (hs_now - hs_prev) * 1000u / (now - t_prev);
        hs_prev = hs_now;
        t_prev = now;

        if (now - nsa_last_vsync_ms > NSA_SIGNAL_TIMEOUT_MS) {
            // ---- no signal ----
            uint32_t irq = save_and_disable_interrupts();
            if (nsa_capturing) nsa_stop_capture();
            nsa_vs_prev_valid = false;
            fb_row_t *b = fb_write_buffer();
            memset(b, 0xFF, sizeof(fb_bufs[0]));
            int y = FB_HEIGHT / 2 - 3 * FB_TEXT_ROW_H;
            fb_text_bar(b, y, "  NO SIGNAL FROM THE NORTH STAR ADVANTAGE");
            if (hs_rate)
                snprintf(s, sizeof s, "  VSYNC: NONE      HSYNC: %lu HZ", (unsigned long)hs_rate);
            else
                snprintf(s, sizeof s, "  VSYNC: NONE      HSYNC: NONE");
            fb_text_bar(b, y + 2 * FB_TEXT_ROW_H, s);
            fb_text_bar(b, y + 4 * FB_TEXT_ROW_H, "  CHECK WIRING, LEVEL SHIFTER, GROUND, AND PIN / POLARITY IN CONFIG.H");
            fb_present();
            restore_interrupts(irq);
            continue;
        }

#if NSA_DEBUG_OVERLAY
        // ---- diagnostics text ----
        float lh = nsa_line_hz, fh = nsa_frame_hz, dh = nsa_dot_hz;
        float hw = nsa_hs_width_us, vw = nsa_vs_width_us;
        uint32_t lh10 = (uint32_t)(lh * 10.0f + 0.5f);
        uint32_t fh100 = (uint32_t)(fh * 100.0f + 0.5f);
        uint32_t hw100 = (uint32_t)(hw * 100.0f + 0.5f);
        uint32_t dk = (uint32_t)(dh / 1000.0f + 0.5f);
        snprintf(s, sizeof s, "LINE %lu.%lu HZ  HSYNC %lu.%02lu US  FRAME %lu.%02lu HZ %lu LINES  VSYNC %lu LN %lu US",
                 (unsigned long)(lh10 / 10), (unsigned long)(lh10 % 10),
                 (unsigned long)(hw100 / 100), (unsigned long)(hw100 % 100),
                 (unsigned long)(fh100 / 100), (unsigned long)(fh100 % 100),
                 (unsigned long)nsa_lines_per_frame, (unsigned long)nsa_vs_lines,
                 (unsigned long)(vw + 0.5f));
        nsa_set_overlay_row(0, s);

        int32_t hst100 = (int32_t)(NSA_H_START_DOTS * 100.0f + 0.5f);
        snprintf(s, sizeof s, "DOT CLOCK %lu.%03lu MHZ %s  H START %ld.%02ld  V START %d  GOT %lu/%d LINES",
                 (unsigned long)(dk / 1000), (unsigned long)(dk % 1000),
                 NSA_H_TOTAL_DOTS > 0 ? "(AUTO)" : NSA_EXACT ? "(EXACT)" : "(FIXED)",
                 (long)(hst100 / 100), (long)(hst100 % 100), NSA_V_START_LINES,
                 (unsigned long)nsa_captured_lines, FB_HEIGHT);
        nsa_set_overlay_row(1, s);

        uint32_t changes = nsa_count_changes();
#if NSA_PHASE_SWEEP
        // ---- sampling phase sweep ----
        if (nsa_sweep_tick >= NSA_SWEEP_SETTLE) {
            nsa_sweep_sum[nsa_sweep_step] += changes;
            nsa_sweep_n[nsa_sweep_step]++;
        }
        if (++nsa_sweep_tick >= NSA_SWEEP_TICKS) {
            nsa_sweep_tick = 0;
            nsa_sweep_step = (nsa_sweep_step + 1) % NSA_SWEEP_STEPS;
            nsa_phase_cycles = nsa_sweep_step;   // used from the next frame on
        }
        uint32_t avg[NSA_SWEEP_STEPS];
        for (int i = 0; i < NSA_SWEEP_STEPS; i++)
            avg[i] = nsa_sweep_n[i] ? nsa_sweep_sum[i] / nsa_sweep_n[i] : 0;
        int best = nsa_sweep_best(avg);
        int len = snprintf(s, sizeof s, "+%d/%d BEST %c%d/%d:", nsa_sweep_step, NSA_SWEEP_STEPS,
                           best < 0 ? '?' : '+', best < 0 ? 0 : best, NSA_SWEEP_STEPS);
        for (int i = 0; i < NSA_SWEEP_STEPS && len < (int)sizeof s - 6; i++) {
            if (!nsa_sweep_n[i]) len += snprintf(s + len, sizeof s - len, " -");
            else len += snprintf(s + len, sizeof s - len, " %lu",
                                 (unsigned long)(avg[i] > 999 ? 999 : avg[i]));
        }
        nsa_set_overlay_row(2, s);
#else
        int x0, x1, y0, y1;
        nsa_find_extent(&x0, &x1, &y0, &y1);
        if (x0 < 0)
            snprintf(s, sizeof s, "PICTURE: NOTHING LIGHT FOUND  CHANGES %lu  OVERLAY OFF: NSA_DEBUG_OVERLAY 0",
                     (unsigned long)changes);
        else
            snprintf(s, sizeof s, "PICTURE X %d-%d  Y %d-%d  CHANGES %lu   OVERLAY OFF: NSA_DEBUG_OVERLAY 0",
                     x0, x1, y0, y1, (unsigned long)changes);
        nsa_set_overlay_row(2, s);
#endif
#endif
    }
}

#endif
