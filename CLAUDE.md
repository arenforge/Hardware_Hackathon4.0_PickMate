# PickMate

Firmware and web app for a screw-counting machine, built by team Proto_Forge for PCB Cupid's
Hardware Hackathon 4.0 (problem 09, automated packaging). You type a number, the machine drops
exactly that many M4 screws into a box, counting each one twice.

Read `README.md` for the overview, `docs/WIRING.md` for pins, power and the first-run procedure,
and `docs/API.md` for the HTTP API.

## State of the project

- Everything was written and tested without the board. **Nothing has run on real hardware yet.**
- The counting logic passes 494 checks in a laptop simulator. The ESP32 pin drivers, the LCD and the
  RGB light compile but are untested.
- The first job on the board is the first-run procedure in `docs/WIRING.md`.

## The machine

**Hardware is now v6 with carrier PCB v2** (`hardware/README.md`): two droppers (M1, M2) with an IR
sensor at each exit, a belt (M3), a sorting box on a servo, and a different pin map. The firmware
work for v6 is done in FirmGen; `docs/FIRMGEN.md` lists what changes. The description below is the
v0.1 prototype the current firmware was written for.


Magazine (M4 diameter, any length) -> drum with 6 grooves on a 28BYJ-48 stepper (one screw per
60 degrees) -> 3D-printed link strip on a second 28BYJ-48 -> IR sensor 1 -> IR sensor 2 -> one
output box. Screws in use: M4 x 10 mm and M4 x 25 mm. A buzzer sounds when the two counts differ.
A servo with up to 4 bays is still supported through the `bayCount` setting (default 1, servo not
needed).

Board: PCB Cupid Glyph S3 Lucid (ESP32-S3, 8 MB flash, no PSRAM, built-in 160 x 80 ST7735 LCD,
NeoPixel on GPIO 33). All pins are in `firmware/main/pins.h`.

Power: one 5 V 2.5 A adapter feeds the ULN2003 boards and the Lucid's USB pin. The team has no buck
converter, so never suggest 12 V. IR modules run from 3V3.

## Layout

| Path | What it is |
| --- | --- |
| `firmware/components/pm_core/` | The machine logic and the whole HTTP API in portable C. No ESP-IDF includes. |
| `firmware/main/` | ESP32 side: `hal_esp.c` (steppers, servo, IR, buzzer, RGB light), `net.c` (Wi-Fi AP + STA), `web.c` (HTTP server), `lcd.c` + `lcd_screen.c` (display), `pins.h`. |
| `firmware/sim/` | Laptop build of the same core: tests, a simulator that serves the web app, the WebAssembly build for the browser demo, an LCD preview. |
| `webapp/` | Plain HTML, CSS and JS, no build step. Gzipped into the firmware by CMake. |
| `tools/` | Build scripts (embed the web app, wrap the WASM, make the LCD font). |
| `firmware/prebuilt/` | Merged image for address 0x0. Stale as soon as any source changes. |

## Commands

Laptop, from `firmware/sim`:

- `make test` runs the 15 scenarios. Run it after any change in `pm_core`.
- `make run` starts the simulator on http://localhost:8080 with the real web app.
- `make wasm` rebuilds `webapp/js/core.wasm.js` (needs clang, wasm-ld, wasi-libc). Run it after any
  change in `pm_core`, or the browser demo runs old logic.
- `make lcd-preview` draws the LCD screens to `lcd-*.ppm`.

Board, from `firmware` with ESP-IDF v5.5 exported (`. <esp-idf>/export.sh`):

- `idf.py set-target esp32s3` once, then `idf.py build flash monitor`.
- If the board is not detected, hold BOOT while plugging in USB.
- While the laptop USB cable is in, the wire from the 5 V rail to the Lucid's USB pin must be off.

## Rules for changes

- Keep `pm_core` free of ESP-IDF code. Hardware goes through `pm_hal_t`.
- A change to `pm_persist_t` or `pm_config_t` changes the saved-data layout: bump
  `PM_PERSIST_MAGIC` in `pm_core.h`. Flashing then resets stock, settings and history.
- A new setting needs an entry in `PM_CFG_KEYS` (`pm_core.c`) and a row in the settings list in
  `webapp/js/app.js`.
- Pin numbers live only in `pins.h`. GPIO 12, 21, 35, 36, 41, 42 (LCD), 33 (NeoPixel), 0, 43, 44
  are taken.
- The board, the laptop simulator and the browser demo must answer the API identically, which is
  why the API is in the core. Do not add API routes in `web.c` except `/api/wifi`.
- Words the UI uses: "magazine" (not tray), "box" when there is one bay. Plain language, no jargon.
- The team may also open `firmware/` in FirmGen (CraftifAI's tool) to build, flash and monitor.

## Known unknowns on the Lucid

- LCD backlight polarity, colour order, inversion and pixel offsets are assumed. The table in
  `docs/WIRING.md` says which define in `pins.h` to change for each symptom.
- NeoPixel colour order is assumed GRB.
- The three on-board buttons are unused because their GPIOs are undocumented. Candidates to probe:
  3, 11, 34, 38, 39, 40, 45, 46, 47, 48. Once found, the plan is Start, Pause/Resume and
  "box is emptied".
- Sensor positions `d1`, `d2`, `dEnd` (12, 15, 19 pockets) are estimates from a CAD screenshot.
  `docs/WIRING.md` has the procedure to measure them.
- Motor directions, speeds and the IR output level may need changing on the first run. All are
  settings in the web app, no reflash needed.
- A buzzer and its transistor may not be fitted. The machine works without them.
