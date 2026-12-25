/*
 * nsa-video-converter: North Star Advantage video -> VGA with a Raspberry Pi Pico
 * Based on mac-se-video-converter by guruthree (MIT licence), see LICENSE.
 *
 * ALL THE SETTINGS YOU ARE LIKELY TO CHANGE ARE IN THIS FILE.
 * The defaults are the values measured and tuned on a real 60 Hz
 * North Star Advantage (see README.md, "Measured timing"). If your machine
 * differs, turn on NSA_DEBUG_OVERLAY to see its signal on screen, and see
 * README.md, "Tuning".
 */

#ifndef CONFIG_H
#define CONFIG_H

// ---------------------------------------------------------------------------
// INPUT SOURCE
// ---------------------------------------------------------------------------
#define INPUT_MODE 1    // 1 = North Star Advantage on GPIO 20/21/22
//#define INPUT_MODE 0  // 0 = built-in moving test pattern (no computer needed)

// ---------------------------------------------------------------------------
// PINS: must be three consecutive GPIOs in this order (VIDEO, HSYNC, VSYNC).
// 20/21/22 are the same pins the Mac SE build uses on a modified Pimoroni
// VGA board. The Advantage signals are 5 V TTL: level shift them to 3.3 V!
// ---------------------------------------------------------------------------
#define NSA_VIDEO_PIN 20
#define NSA_HSYNC_PIN 21
#define NSA_VSYNC_PIN 22

// ---------------------------------------------------------------------------
// SIGNAL POLARITY (manual Table 6-4; jumpers W1-W3 on the main board can change it)
// Manual: HSYNC is a positive-going pulse, VSYNC is negative-going,
// video is high = light.
// ---------------------------------------------------------------------------
#define NSA_HSYNC_ACTIVE_HIGH 1
#define NSA_VSYNC_ACTIVE_HIGH 0
#define NSA_VIDEO_HIGH_IS_LIGHT 1

// ---------------------------------------------------------------------------
// HORIZONTAL TIMING
//
// Two ways to set the dot clock:
//  - fixed (NSA_H_TOTAL_DOTS 0): NSA_DOT_CLOCK_HZ is used as is. If the
//    system clock is a whole multiple of it, sampling is exact (best).
//  - auto (NSA_H_TOTAL_DOTS > 0): the line (HSYNC) frequency is measured all
//    the time and dot clock = NSA_H_TOTAL_DOTS x line frequency. Only for a
//    machine whose timing drifts; it uses a fractional divider (some jitter).
// ---------------------------------------------------------------------------
// Measured on a real Advantage: 15625 Hz lines (64 us). The width of text
// on screen (11 characters of 8 dots took ~103 samples at 16 MHz) puts the
// dot clock at 13.5 MHz = 864 dots x 15625 Hz. When the system clock is an
// exact multiple of the dot clock (189 MHz = 14 x 13.5 MHz), every pixel is
// sampled exactly 14 Pico cycles apart: no fractional divider, no jitter.
#define NSA_H_TOTAL_DOTS 0               // 0 = use the fixed NSA_DOT_CLOCK_HZ below
#define NSA_DOT_CLOCK_HZ 13500000        // whole number of Hz

// Dots from the START (leading edge) of the HSYNC pulse to the first visible
// pixel. Fractions are allowed for fine adjustment (steps of 1/14 dot at
// 189 MHz, e.g. 196.5 or 196.25).
#define NSA_H_START_DOTS 197.5f          // fine tune: bigger moves the picture left

// ---------------------------------------------------------------------------
// VERTICAL TIMING
// HSYNC pulses from the END of the VSYNC pulse to the first visible line.
// ---------------------------------------------------------------------------
#define NSA_V_START_LINES 5              // fine tune: bigger moves the picture up

// ---------------------------------------------------------------------------
// PICTURE
// ---------------------------------------------------------------------------
#define NSA_WIDTH 640                    // pixels per line (multiple of 32)
#define NSA_HEIGHT 240                   // visible lines

// ---------------------------------------------------------------------------
// DIAGNOSTICS
// ---------------------------------------------------------------------------
// 1 = draw the measured timing in the bottom three text rows of the picture.
// Turn off (0) once everything lines up.
#define NSA_DEBUG_OVERLAY 0

// 1 = find the steadiest sampling point automatically: the converter steps
// the sampling position through one dot (12 steps at 192 MHz, 3 seconds
// each, then repeats) and shows how many pixels flicker at each step on the
// bottom row. Needs NSA_DEBUG_OVERLAY 1 and a still screen on the Advantage.
// Add the BEST value it shows to NSA_H_START_DOTS, then set this back to 0.
#define NSA_PHASE_SWEEP 0

// show the "no signal" screen when no VSYNC arrives for this long
#define NSA_SIGNAL_TIMEOUT_MS 100

// ---------------------------------------------------------------------------
// VGA OUTPUT: 640x480 @ 60 Hz, each Advantage line shown twice.
// Colours are BGR555 for the VGA board's resistor DAC.
// ---------------------------------------------------------------------------
#define VGA_WHITE 0x03E0   // green phosphor (default)
// #define VGA_WHITE 0x7FFF   // white
// #define VGA_WHITE 0x01DF   // amber phosphor
#define VGA_BLACK 0x0000

// System clock: a whole multiple of the dot clock for exact sampling.
// 189 MHz = 14 x 13.5 MHz. The VGA pixel clock is the system clock divided
// by the whole number nearest 25 MHz (189 / 8 = 23.625 MHz, 640x480 with
// standard 800 x 525 timing at 56 Hz).
// Other pairs that work: 16 MHz dots -> 192000, 13 MHz -> 156000,
// 14 MHz -> 168000.
#define SYS_CLOCK_KHZ 189000

#endif
