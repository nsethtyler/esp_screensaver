# ESP32 CYD Demoscene Screensaver

12 classic demoscene effects running on the ELEGOO E32R28T (2.8" ESP32 CYD). Tap the screen to cycle effects.

## Effects

| # | Name | Notes |
|---|------|-------|
| 0 | Plasma | Sine-wave interference with HSV color wheel |
| 1 | Fire | Doom-style fire simulation |
| 2 | Starfield | 3D perspective warp with motion trails |
| 3 | DVD | Bouncing logo with corner-hit detection |
| 4 | Tunnel | Rotozoom checkerboard tunnel |
| 5 | Matrix Rain | Falling character columns |
| 6 | Lissajous | Animated parametric curves with color trail |
| 7 | Sine Waves | Three scrolling layered waves |
| 8 | Game of Life | Conway's cellular automaton with age coloring |
| 9 | Metaballs | Organic blobby fields |
| 10 | Bouncing Balls | Physics balls with specular highlight |
| 11 | Mandelbrot | Slow zoom into the Elephant Valley |

## Hardware

**ELEGOO E32R28T** — ESP32-WROOM-32E + ILI9341 320×240 display + XPT2046 resistive touch. USB-C, no external wiring required.

### Pin assignments

| Function | Pin |
|----------|-----|
| TFT MOSI | 13 |
| TFT SCLK | 14 |
| TFT CS | 15 |
| TFT DC | 2 |
| TFT Backlight | 21 |
| Touch CLK | 25 |
| Touch MISO | 39 |
| Touch MOSI | 32 |
| Touch CS | 33 |

## Build & Flash

Requires [PlatformIO](https://platformio.org/).

```bash
# Build
pio run

# Flash
pio run --target upload

# Monitor
pio device monitor --baud 115200
```

If the board doesn't enter download mode automatically: hold **BOOT**, press **RESET**, release **RESET**, release **BOOT**, then re-run upload.

## Implementation notes

- **Rendering:** All drawing goes into a `TFT_eSprite` (double-buffer) to eliminate tearing. The full 320×240 16-bit sprite (150 KB) doesn't fit in the ESP32's ~110 KB max contiguous heap block, so a 320×120 half-screen sprite is used and the frame is rendered in two passes.
- **Touch:** The XPT2046 is on a separate SPI bus from the display (pins 25/39/32/33). It's driven via bit-bang rather than a library, which is the only reliable approach on this board.
- **TFT_eSPI config:** All pin definitions are passed via `build_flags` in `platformio.ini` with `-DUSER_SETUP_LOADED`, rather than relying on `include/User_Setup.h` being picked up by the library's own translation unit.
