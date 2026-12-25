# nsa-video-converter

Shows the **North Star Advantage**'s built-in display on a VGA monitor, using
a Raspberry Pi Pico. It reads the three signals the Advantage sends to its
own CRT (video, horizontal sync and vertical sync, on main board connector
**J7**), captures the 640×240 bitmap, and outputs 640×480 VGA with every line
shown twice, so the picture keeps the shape of the original screen. Text and
graphics come out pixel-exact, with no flicker or jitter.

Based on [mac-se-video-converter](https://github.com/guruthree/mac-se-video-converter)
by guruthree (MIT licence).

**Status: working on a real 60 Hz North Star Advantage.** The defaults in
`config.h` are the values measured and tuned on that machine. 50 Hz machines
are untested; see [Tuning](#tuning).

## Measured timing

What the converter measured on the tested Advantage, and what it uses:

| | Measured / used | Notes |
|---|---|---|
| Line rate | 15,625 Hz (64.0 µs per line) | steady; reads 15,624.8 Hz on the Pico's timer |
| Dot clock | **13.5 MHz**, 864 dots per line | worked out from the width of on-screen text, then confirmed pixel-exact |
| HSYNC | positive pulse, about 11–12 µs | |
| Frame rate | 59.64 Hz, 262 lines per frame | |
| VSYNC | negative pulse, 14 lines (896 µs) | leaves 248 lines between pulses |
| Video | high = lit pixel | |
| Visible picture | 640 dots × 240 lines | |
| First visible pixel | **197.5 dots** after the HSYNC leading edge (about 14.6 µs) | `NSA_H_START_DOTS` |
| First visible line | **5 lines** after the end of VSYNC | `NSA_V_START_LINES` |

The polarities match Table 6-4 of the ADVANTAGE Technical Manual with the
main board jumpers at their factory settings. Jumpers W1–W3 can change them.

Things that did *not* work, in case they save someone time:

* **A 16 MHz dot clock** (16 MHz ÷ 1024 also gives 15,625 Hz lines):
  sampling was about 18% too fast, so roughly one column in six was doubled.
* **A fractional PIO clock divider**: pixels jittered from line to line. The
  Pico's system clock has to be a whole multiple of the dot clock. 189 MHz is
  exactly 14 × 13.5 MHz, so every pixel is sampled exactly 14 cycles apart.
* **Non-standard VGA line timing** (768 clocks per line instead of 800): an
  LCD monitor resampled it unevenly. The output now uses the standard
  800 × 525 timing for 640×480.

## Hardware

* Raspberry Pi Pico (RP2040)
* VGA output: a Pimoroni / pi3g VGA demo base, or the DIY resistor build
  used by mac-se-video-converter
* **Level shifting, 5 V → 3.3 V, for the three signals.** The Advantage uses
  5 V TTL and the Pico's pins are **not 5 V tolerant**. Use a logic level
  converter (Advantage on the high-voltage side, Pico on the low-voltage
  side), a Schmitt-trigger buffer powered from 3.3 V with 5 V-tolerant inputs
  (see [Signal quality](#signal-quality)), or a resistor divider per signal
  (e.g. 1 kΩ in series, 2 kΩ to ground).
* A **ground** wire between the Advantage and the Pico.
* Power the Pico from USB, or another 5 V supply into VSYS.
  **Do not connect J7's +12 V to the Pico.**

### Wiring

| Advantage J7 signal | Through the level shifter to | Pico pin |
|---|---|---|
| Video | GPIO 20 | 26 |
| Horizontal sync | GPIO 21 | 27 |
| Vertical sync | GPIO 22 | 29 |
| Ground | GND | 28 (or any GND) |

The J7 pin numbers are in **Table 6-4** of the ADVANTAGE Technical Manual.
You can tap the signals with the CRT still connected, or unplug the CRT and
use J7 directly.

On a Pimoroni VGA board, GPIO 20–22 need the same small modification as the
Mac SE build: headers for GP20 and GP21 with their SD card traces cut, plus
GP22. The three pins must be consecutive, in this order. Other choices can be
set in `config.h`.

## Building

You need:

* the [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
  (developed with 2.3.1) and its ARM compiler, CMake and Ninja
* [pico-extras](https://github.com/raspberrypi/pico-extras), for the scanvideo VGA library
* Python 3 (the SDK runs a small script while building)

### Windows (VS Code)

1. Install VS Code and its **Raspberry Pi Pico** extension. Create and build
   one example project with it (any template, e.g. "blink"), so it downloads
   the SDK, compiler, CMake, Ninja, picotool and pioasm into
   `%USERPROFILE%\.pico-sdk`.
2. Install Python 3 if you don't have it (`winget install Python.Python.3.12`,
   or from python.org with "Add python.exe to PATH" ticked).
3. Put this project's folder next to a `pico-extras` folder. If there isn't
   one, `build.ps1` clones it there for you. Or pass a location with
   `-Extras <path>`.
4. Open the project folder in VS Code and press **Ctrl+Shift+B**, or run:

   ```
   powershell -ExecutionPolicy Bypass -File .\build.ps1
   ```

   Add `-Clean` to start from an empty `build` folder, e.g. after updating
   the tools.

`build.ps1` finds the tools the extension installed, the prebuilt `pioasm`
and `picotool`, and Python. It copies `pico_sdk_import.cmake` and
`pico_extras_import.cmake` into the project, then runs CMake and Ninja.

### Linux / macOS

```
export PICO_SDK_PATH=/path/to/pico-sdk
export PICO_EXTRAS_PATH=/path/to/pico-extras
cp $PICO_SDK_PATH/external/pico_sdk_import.cmake .
cp $PICO_EXTRAS_PATH/external/pico_extras_import.cmake .
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Test pattern

To check the VGA side without the Advantage, set `INPUT_MODE 0` in
`config.h`. The Pico then shows a moving 640×240 test pattern:

![Moving test pattern, as the converter outputs it](test-pattern.gif)

It has a 1-pixel border around the edges, a frame counter, scrolling
checkerboards, a grid, a bouncing ball, a line sweeping across, and dither
swatches including 1-pixel stripes.

### Flashing

Hold **BOOTSEL** on the Pico while plugging it in, then copy `build/nsa.uf2`
onto the RPI-RP2 drive. After changing `config.h`, build and copy again.

## Settings

Everything is in `config.h`. The defaults are the tested values above.

| Setting | Default | What it does |
|---|---|---|
| `INPUT_MODE` | `1` | 1 = North Star Advantage, 0 = moving 640×240 test pattern (no computer needed) |
| `NSA_VIDEO_PIN`, `NSA_HSYNC_PIN`, `NSA_VSYNC_PIN` | 20, 21, 22 | input pins (three consecutive GPIOs) |
| `NSA_HSYNC_ACTIVE_HIGH` | `1` | horizontal sync is a positive pulse |
| `NSA_VSYNC_ACTIVE_HIGH` | `0` | vertical sync is a negative pulse |
| `NSA_VIDEO_HIGH_IS_LIGHT` | `1` | video high = lit pixel |
| `NSA_DOT_CLOCK_HZ` | `13500000` | the Advantage's dot clock |
| `NSA_H_TOTAL_DOTS` | `0` | 0 = fixed dot clock. Above 0 = dot clock worked out from the measured line rate (only for machines whose timing drifts; less precise) |
| `NSA_H_START_DOTS` | `197.5f` | dots from the HSYNC leading edge to the first visible pixel. Bigger moves the picture left; steps of 1/14 dot are possible |
| `NSA_V_START_LINES` | `5` | lines from the end of VSYNC to the first visible line. Bigger moves the picture up (8 at most, since 248 − 240 = 8) |
| `NSA_DEBUG_OVERLAY` | `0` | 1 = show the measured signal in three text rows at the bottom of the picture |
| `NSA_PHASE_SWEEP` | `0` | 1 = search automatically for the steadiest sampling point (needs `NSA_DEBUG_OVERLAY 1`) |
| `VGA_WHITE` | green phosphor | colour of lit pixels: green, white or amber |
| `SYS_CLOCK_KHZ` | `189000` | Pico system clock, a whole multiple of the dot clock (189 MHz = 14 × 13.5 MHz) |

**Changing the dot clock** also means changing `SYS_CLOCK_KHZ` to a whole
multiple of it that the Pico's PLL can make. For example: 13 MHz → 156000,
14 MHz → 168000, 16 MHz → 192000. The VGA pixel clock is the system clock
divided by the whole number nearest 25 MHz, so 189 MHz gives 23.625 MHz
(640×480 at 56 Hz).

## What you'll see

* **The Advantage's picture**, in green. The output refreshes at 56 Hz and the
  Advantage at 59.6 Hz. With triple buffering the output only switches between
  complete frames, so there's no tearing; now and then a frame is skipped.
* **"NO SIGNAL FROM THE NORTH STAR ADVANTAGE"** if no vertical sync arrives.
  The screen also shows whether horizontal sync is seen and at what rate. With
  neither, check the wiring, ground and level shifter. With HSYNC but no
  VSYNC, check the VSYNC wire and `NSA_VSYNC_ACTIVE_HIGH`.
* **The diagnostics readout**, with `NSA_DEBUG_OVERLAY 1`. This one is from the
  tested machine, partway through tuning, with "LOAD SYSTEM" on screen:

  ```
  LINE 15624.8 HZ  HSYNC 11.26 US  FRAME 59.64 HZ 262 LINES  VSYNC 14 LN 896 US
  DOT CLOCK 13.500 MHZ (EXACT)  H START 196.50  V START 0  GOT 240/240 LINES
  PICTURE X 1-87  Y 6-24  CHANGES 0   OVERLAY OFF: NSA_DEBUG_OVERLAY 0
  ```

  * Row 1 is measured from the signal: line rate, HSYNC width, frame rate,
    lines per frame, and the length of VSYNC.
  * Row 2 is what the converter is using. EXACT means whole-cycle sampling.
    GOT is how many of the 240 lines were captured in the last frame.
  * Row 3 shows where lit pixels are in the captured picture (the readout's
    own rows excluded). CHANGES is how many pixels changed since the
    previous check, a tenth of a second earlier: 0 on a still screen, apart
    from a blinking cursor.

## Tuning

Only needed if your machine differs from the tested one, e.g. a 50 Hz
Advantage. Turn on `NSA_DEBUG_OVERLAY` and put a screen on the Advantage
that reaches all four edges, such as a full page of text.

1. **Signal.** Check row 1 against the manual. If the numbers look halved or
   odd, a sync polarity setting is probably wrong.
2. **Dot clock.** If it's wrong, text is stretched or squashed and some
   columns are doubled or missing. Measure a known width of text: the
   Advantage shows 80 characters of 8 dots, so 11 characters with the last
   one 7 dots wide should cover 87 pixels. Then scale `NSA_DOT_CLOCK_HZ` by
   (expected width ÷ measured width), keep dots per line a whole number,
   and pick a matching `SYS_CLOCK_KHZ`.
3. **Horizontal position, `NSA_H_START_DOTS`.** With content that uses the
   full width, aim for PICTURE X 0–639: the last column showing and nothing
   lost on the left. On the tested machine, 196.5 put the first column one
   dot early and dropped the last one; 197.5 is exact.
4. **Vertical position, `NSA_V_START_LINES`.** The bottom text row should be
   complete, nothing should be cut off at the top, and GOT should say 240/240.
5. **Flicker.** If CHANGES stays above 0 on a still screen, set
   `NSA_PHASE_SWEEP 1` and rebuild. The converter steps the sampling point
   through one dot (14 steps of 3 seconds each) and shows the average flicker
   for each, e.g. `+5/14 BEST +3/14: 4 2 0 0 0 1 3 ...`. Add BEST to
   `NSA_H_START_DOTS` (e.g. 197.5 + 3/14), then set the sweep back to 0. If
   every step flickers about the same, the cause is electrical: see
   [Signal quality](#signal-quality).
6. **Monitor.** If the monitor crops an edge of the picture, run its **Auto
   Adjust** (with the [test pattern](#test-pattern) if necessary: its 1-pixel
   border should show on all four sides). The tested Dell LCD needed this once
   for the 56 Hz mode, and remembers it.
7. Set `NSA_DEBUG_OVERLAY 0` and rebuild.

## Signal quality

If flicker doesn't depend on the sampling point, the signal edges are
probably noisy or slow. Things that help:

* Short wires, with a ground wire run alongside the signal wires.
* Avoid plain resistor dividers on HSYNC: they slow the edges down.
* Best: a Schmitt-trigger buffer powered from 3.3 V with 5 V-tolerant inputs,
  e.g. a 74LVC14 (inverting) or 74LVC1G17 / 74LVC2G17 (non-inverting). It
  level shifts and cleans up the edges in one chip. With the inverting
  74LVC14, flip all three polarity settings in `config.h`.

## How it works

* **Core 0, input.** A PIO state machine on pio1 waits for the end of
  vertical sync. On every HSYNC leading edge it then waits
  `NSA_H_START_DOTS` and samples 640 pixels, running at the full 189 MHz
  system clock with exactly 14 cycles per pixel. The program is assembled
  in C at start-up, so the sync polarity settings change the program itself,
  and no `.pio` file or pioasm step is needed. DMA channel 6 throws away the
  lines above the picture, then chains to channel 7, which stores 240 lines.
  A GPIO interrupt on both edges of both syncs measures the signal. At each
  vertical sync it publishes the finished frame and restarts the capture.
* **Core 1, output.** The pico-extras scanvideo library (pio0, DMA channels
  0–2) produces 640×480 with standard 800 × 525 timing, at 23.625 MHz
  (189 MHz ÷ 8, 56 Hz), showing each of the 240 lines twice.
* **Triple buffering.** The input fills one buffer, one holds the newest
  complete frame, and the output shows the third. The output only switches at
  the start of its own frame, so there's no tearing.

Frame buffer format, for anyone adding another input source: 240 rows ×
80 bytes, 1 bit per pixel, bit 0 = the leftmost pixel of each byte,
1 = black.

## Files

| File | Contents |
|---|---|
| `config.h` | all settings |
| `main.c` | start-up: clocks, buffers, the two cores |
| `nsa_input.h` | North Star Advantage capture, measurements, readout, phase sweep |
| `vga_out.h` | VGA output |
| `framebuffer.h` | triple buffering, drawing helpers, 5×7 font |
| `testpattern.h` | the built-in test pattern (`INPUT_MODE 0`) |
| `test-pattern.gif` | animation of the test pattern, for this README |
| `CMakeLists.txt` | build definition |
| `build.ps1`, `.vscode/tasks.json` | Windows build script and VS Code build task |

## Licence

MIT, see `LICENSE`. Based on mac-se-video-converter, Copyright (c) 2022–2025
guruthree.
