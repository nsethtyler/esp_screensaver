# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

# ESP32 CYD Demoscene Screensaver

## Project overview

A PlatformIO/Arduino project for the ELEGOO E32R28T (2.8" ESP32-32E display module).
Five classic demoscene effects cycle on tap: plasma wave, fire simulation, starfield
warp, bouncing DVD logo, and tunnel zoom. All rendering uses double-buffered sprites
via TFT_eSprite to eliminate tearing.

## Hardware

- Board: ELEGOO E32R28T (ESP32-WROOM-32E + ILI9341 320×240 + XPT2046 resistive touch)
- USB-C for power and flashing
- No external wiring required — everything is onboard

### Critical pin assignments (CYD-specific)

| Function       | Pin  |
|----------------|------|
| TFT MOSI       | 13   |
| TFT SCLK       | 14   |
| TFT CS         | 15   |
| TFT DC         | 2    |
| TFT RST        | -1 (tied to EN) |
| Backlight      | 21   |
| Touch CS       | 33   |
| SPI frequency  | 40 MHz |
| Touch SPI freq | 2.5 MHz |

## Project structure

```
demoscene/
├── CLAUDE.md               ← you are here
├── platformio.ini
├── include/
│   └── User_Setup.h        ← TFT_eSPI config (do not auto-generate)
└── src/
    └── main.cpp
```

## platformio.ini

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
lib_deps =
  bodmer/TFT_eSPI @ ^2.5.43
  bodmer/TFT_eSprite @ ^2.5.43
```

## include/User_Setup.h

This file is the canonical TFT_eSPI configuration for the CYD. Do not let the
library's own User_Setup.h take precedence. Always place this in `include/` and
ensure `platformio.ini` does not override the include path.

```cpp
#define ILI9341_DRIVER
#define TFT_WIDTH  240
#define TFT_HEIGHT 320

#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST  -1
#define TFT_BL   21

#define TOUCH_CS 33

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4

#define SPI_FREQUENCY       40000000
#define SPI_TOUCH_FREQUENCY  2500000
```

## Display and coordinate system

- Physical resolution: 320×240 in landscape (`tft.setRotation(1)`)
- W = 320, H = 240 throughout the codebase
- All drawing goes into a full-screen TFT_eSprite (`spr`), then pushed via
  `spr.pushSprite(0, 0)` — never draw directly to `tft` in the render loop
- Color depth: 16-bit RGB565

## Effects

### 1. Plasma (`drawPlasma`)
- Sine-wave interference pattern using 4 overlapping waves
- State: `float plasmaT` (increments 0.05 per frame)
- Renders in 2×2 pixel blocks for speed (~20 FPS target)
- Color mapping: 0–255 value → full HSV hue wheel via `plasmaColor()`
- Speed optimization: replace `sin()` calls with a 256-entry lookup table
  (`sinTable[]`) computed once in `setup()`

### 2. Fire (`drawFire` + `updateFire`)
- Doom-style fire simulation on a reduced-resolution grid
- Grid: `FIRE_W 80` × `FIRE_H 60`, upscaled 4× to fill screen (320×240)
- State: `uint8_t fire[FIRE_W * FIRE_H]` — **do not increase without checking
  free heap first** (target: heap > 60 KB after allocation)
- Palette: `uint16_t firePalette[256]` — black → red → orange → yellow → white
- Bottom row re-seeded each frame to sustain the flame
- Cooling: `random(0, 3)` subtracted per cell per frame with random horizontal drift
- Re-initialise via `initFire()` whenever this effect is switched to

### 3. Starfield (`drawStarfield`)
- 3D perspective projection of `NUM_STARS 200` stars
- Each star: `{float x, y, z, px, py}` — px/py are previous screen coords for trail
- Stars move toward viewer (z decreases by `speed = 8.0` per frame)
- Brightness scales with proximity: mapped from z range [1, W] → [255, 30]
- Trail drawn from previous to current screen position for streak effect
- Stars that exit z ≤ 0 are respawned at random x/y, z = W
- Re-initialise via `initStars()` on effect switch

### 4. DVD (`drawDVD`)
- Bouncing rectangle (80×40 px) with "DVD" text
- State: `float dvdX, dvdY, dvdDX, dvdDY` — persists across frames
- Color randomises on every wall bounce; tracks corner hits in `int cornerHits`
- Corner hit detection: both X and Y walls within 1px simultaneously
- Shows "CORNER!!!" overlay text for the frame of a corner hit
- Re-initialise via `initDVD()` on effect switch

### 5. Tunnel (`drawTunnel`)
- Rotozoom checkerboard tunnel using `atan2` + `sqrt` per pixel
- State: `float tunnelT` (increments 0.03 per frame)
- Renders in 2×2 blocks for speed (~15 FPS target)
- Two-color pattern (orange / blue) based on XOR of distance and angle bands
- Intensity fades with distance for depth cue

## Frame loop

```
loop():
  check touch (debounced — wasTouched flag)
  on new touch → increment effectIndex, set showName = true, re-init effect
  spr.fillSprite(TFT_BLACK)
  switch(effectIndex) → call draw function
  if showName && < 1500ms → render effect name centered at bottom
  spr.pushSprite(0, 0)
```

Effect cycling order: Plasma (0) → Fire (1) → Starfield (2) → DVD (3) → Tunnel (4) → wrap

## Touch handling

- `tft.getTouch(&x, &y)` returns true when pressed
- Debounce via `bool wasTouched` — only trigger on rising edge (false → true)
- Touch calibration: run calibration sketch once, paste 5 values into `User_Setup.h`
  as `#define TOUCH_CALIBRATION_DATA`

## Performance targets and constraints

| Effect    | Target FPS | Notes |
|-----------|------------|-------|
| Starfield | ~60        | Simple per-star math |
| DVD       | ~60        | Trivial computation |
| Fire      | ~35        | Grid size is the lever |
| Plasma    | ~20        | Sin LUT improves to ~25 |
| Tunnel    | ~15        | atan2/sqrt is expensive |

**FPS instrumentation** (add temporarily, remove before final build):
```cpp
static uint32_t last = 0; static int frames = 0;
frames++;
if (millis() - last > 1000) {
  Serial.printf("FPS: %d  Heap: %d\n", frames, ESP.getFreeHeap());
  frames = 0; last = millis();
}
```

**Memory budget:**
- Fire grid at 80×60: ~4.8 KB
- Full-screen 16-bit sprite (320×240): ~150 KB — this is the dominant allocation
- Always check `ESP.getFreeHeap()` after sprite init; target > 50 KB free
- The CYD base model has no PSRAM — do not use `ps_malloc`

## Known issues and constraints

- **No PSRAM** on base E32R28T — all buffers must fit in 520 KB SRAM
- **Tunnel and Plasma are CPU-bound** — do not add `delay()` in the loop
- **Touch CS conflict**: XPT2046 shares SPI bus with display; ensure `TOUCH_CS 33`
  is defined or touch reads will corrupt display output
- **Backlight pin 21**: driven by BSS138 FET, active HIGH — initialise in `setup()`
  with `pinMode(21, OUTPUT); digitalWrite(21, HIGH);`
- **setRotation(1)** must be called after `tft.init()` — default is portrait

## Planned extensions (not yet implemented)

- Long-press (> 1s) to show effect selection menu with all 5 thumbnails
- Autoplay mode: auto-cycle every 30 seconds
- Screensaver trigger: activate after N minutes of no touch (pairs with data
  concentrator or OK-to-wake projects)
- Sine lookup table for plasma/tunnel speedup
- Audio sync: buzzer pitched to plasma brightness value

## Build and flash

```bash
# Build
pio run

# Flash
pio run --target upload

# Monitor
pio device monitor --baud 115200
```

If the board doesn't enter download mode automatically, hold BOOT, press RESET,
release RESET, release BOOT — then re-run upload.
