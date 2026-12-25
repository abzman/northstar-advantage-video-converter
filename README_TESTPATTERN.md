# Standalone test-pattern mode for mac-se-video-converter

This adds an input source that **generates a moving 512×342 test pattern** in
place of sampling a Mac Plus/SE/Classic. The VGA and composite output code is
untouched, so you can build and debug the output hardware with no Mac attached.

## Files

| File | What it is |
|---|---|
| `testpattern.h` | **New.** Test pattern generator; drop-in replacement for `se.h` |
| `mac.c` | **Replaces** the original. Adds an `INPUT_MODE` selector |
| `README_TESTPATTERN.md` | This file |

Everything else (`vga.h`, `composite.h`, `dac.pio`, `videoinput.pio`,
`lookuptable.h`, `se.h`, `CMakeLists.txt`) stays as it is in the original repository.

## Setup

1. `git clone https://github.com/guruthree/mac-se-video-converter`
2. Copy `testpattern.h` and `mac.c` from here into the clone, overwriting `mac.c`.
3. Build exactly as the upstream README says (Pico SDK + Pico Extras,
   `pico_sdk_import.cmake` and `pico_extras_import.cmake` in the root,
   `mkdir build generated`, `cd build && cmake .. && make`).
4. Copy `build/mac.uf2` to the Pico.

In `mac.c`:

```c
#define OUTPUT_MODE 0   // 0 = VGA (1024x768@70), 1 = PAL composite
#define INPUT_MODE 1    // 0 = real Mac, 1 = test pattern
```

## Hardware needed for standalone use

* Raspberry Pi Pico (RP2040)
* VGA: a Pico VGA demo base (Pimoroni / pi3g / DIY), or the cheap 47 Ω resistor build
  from the upstream README. Composite: the resistor DAC on GPIO 0–4.
* USB power for the Pico.

You **don't** need the logic level converter, the ATX power harness, or the
GP20/21/22 header modifications. Nothing is driven or read on those pins in
this mode.

> If you've already cut the VBUS–VSYS trace on a Pimoroni board for Mac power,
> USB will no longer power the Pico. Feed 5 V into VSYS instead (pin 39), or
> bridge the trace again while testing.

## What's on screen

Everything is 1 bit per pixel at the Mac's native 512×342, refreshed at the
Mac's 60.15 Hz:

* **1 px border** around the full frame: checks for cropping and centring.
* **Frame counter** (top left): proves the generator is running and lets you spot dropped frames.
* **Checkerboard band, 8 px squares, scrolling left 1 px/frame**: shows tearing
  from the 60 Hz → 70 Hz conversion, plus horizontal pixel accuracy.
* **Dotted 32 px grid and centre crosshair**: geometry and aspect ratio.
* **Bouncing XOR ball**: smooth motion in both axes.
* **Vertical line sweeping across the screen 1 px/frame**: a missing or doubled column shows up straight away.
* **Dither swatches** (white, 12.5 %, 25 %, 50 % checker, 1 px vertical lines,
  1 px horizontal lines, 75 %, black): the 1 px columns are the hardest test
  of pixel sampling. In composite mode the 1 px horizontal lines will beat
  because every 5th line is skipped (`CONVERSION_MODE 1`), which is expected.
* The **onboard LED** blinks about twice a second as a heartbeat.

Some tearing on VGA is normal. The real converter has it too, because a
60.15 Hz picture is shown at 70.2 Hz.

## Adding your own video source later

The output side reads one buffer only. Any input source just has to fill it:

```c
uint8_t sebuffer[342][64];   // MAX_LINES x LINEBUFFER_LEN_8
// 1 bit per pixel, 8 pixels per byte
// bit 0 (LSB) = leftmost pixel of the byte, bit 7 = rightmost
// 1 = BLACK, 0 = WHITE   (with INVERTED_SIGNAL 0)
```

To add one:

1. Copy `testpattern.h` to e.g. `myinput.h`. Keep the block of `#define`s,
   `sebuffer` and `last_vsync_time` at the top.
2. Replace the generator with your capture code, providing `myinput_init()`
   and `myinput_main()`. Write into a private buffer and `memcpy` it to
   `sebuffer` once per frame, as `tp_present()` does, to keep tearing low.
3. In `mac.c`, add `#elif INPUT_MODE == 2` branches next to the existing ones
   (the `#include` and the calls in `main()`).

Resources the outputs already use, which your source must stay off:

* **pio0** and **DMA channels 0–2**: scanvideo (VGA)
* **core 1**: the output
* Output pins: GPIO 0–15 (colour) and 16–17 (sync) on the VGA demo base, or GPIO 0–4 for the composite DAC

Free for you: **pio1**, the other DMA channels, **core 0**, and
GPIO 20/21/22 (the old Mac input pins, already broken out on a modified Pimoroni board).
The system clock is fixed at **188 MHz** because the output timings divide from it,
so pick your input sampling divisors with that in mind.

If your source isn't 512×342, scale or crop it into `sebuffer`. Alternatively,
change `MAX_LINES`/`WIDTH_PIXELS`. `vga.h` centres vertically on its own, but
check the 1024×768 mode's `h_active` (512 after pixel doubling) before going wider.
