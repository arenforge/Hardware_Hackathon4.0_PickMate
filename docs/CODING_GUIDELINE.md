# PickMate coding guideline

## Architecture
- `firmware/components/pm_core/` holds all machine logic and the whole HTTP API, in portable C11.
  It must never include an ESP-IDF header. Hardware is reached only through the `pm_hal_t`
  function table (move a stepper, read an IR sensor, set the servo, light, buzzer).
- `firmware/main/` is the ESP32-S3 side only: `hal_esp.c` implements `pm_hal_t`, `net.c` Wi-Fi,
  `web.c` the HTTP server, `lcd.c` + `lcd_screen.c` the display, `main.c` glue.
- The board, the laptop simulator (`firmware/sim`) and the browser demo must answer the HTTP API
  identically, so API routes live in `pm_core` (`pm_api.c`). The only route in `web.c` is `/api/wifi`.
- `lcd_screen.c` stays free of ESP-IDF calls so the screens can be previewed on a laptop
  (`make lcd-preview`).

## Pins and hardware
- Every GPIO number lives only in `firmware/main/pins.h`, with a comment saying what it drives.
  The source of truth for wiring is PCB v2 (`hardware/README.md`).
- Reserved: 12, 21, 35, 36, 41, 42 (LCD), 33 (NeoPixel), 0 (boot), 43, 44 (serial). Do not reuse.
- Power is a single 5 V 2 A supply. Never design for 12 V.
- Turn all four stepper coils off whenever a stepper is idle.
- IR modules run from 3V3; read their output level from a setting, not a constant.
- Anything that may need changing on the real machine (directions, speeds, sensor levels, servo
  angles, positions) is a setting editable from the web app, not a `#define`, so no reflash is needed.

## Naming
- C functions and variables: `snake_case`. Public core symbols start with `pm_`
  (`pm_tick`, `pm_status`, `pm_config`); file-local helpers are `static` with no prefix.
- Types end in `_t` (`pm_config_t`, `pm_hal_t`). Macros and constants are `UPPER_CASE`,
  with `PM_` for core ones and `PIN_` for pins.
- Each ESP-side file logs with its own `static const char *TAG = "<module>";` and `ESP_LOGx`.

## Concurrency and timing
- The core is not thread-safe. Every `pm_*` call from outside the machine task goes between
  `core_lock()` and `core_unlock()`.
- The machine task ticks every 5 ms (`CONFIG_FREERTOS_HZ=1000`). Nothing in `pm_tick` or the HAL
  may block or `vTaskDelay`; use state machines and timestamps.
- Keep ISRs minimal: record the edge and a timestamp, do the work in the tick.

## Saved data and settings
- Changing `pm_persist_t` or `pm_config_t` changes the flash layout: bump `PM_PERSIST_MAGIC` in
  `pm_core.h` (flashing then resets stock, settings and history).
- A new setting needs an entry in `PM_CFG_KEYS` (`pm_core.c`) with min, max and default, and a
  row in the settings list in `webapp/js/app.js`.
- Flash writes are debounced (wait until changes stop for 3 s), never written on every change.

## Quality bar
- Builds with no warnings: the laptop build uses
  `-Wall -Wextra -Wshadow -Wconversion`; the ESP-IDF build must be warning-free too.
- `cd firmware/sim && make test` must pass after every change to `pm_core`. New behaviour gets a
  new scenario in `test_core.c` that compares what the firmware believes with what really fell
  into the pretend box.
- After a change to `pm_core`, rebuild the browser demo with `make wasm` so it does not run old logic.
- Check return codes of ESP-IDF calls; log and degrade gracefully (for example, the machine keeps
  working if the LCD fails to start).

## Comments and wording
- Comments explain why, in plain English, short. No commented-out code.
- Words used in the UI and logs: "magazine" (not tray), "dropper", "belt", "box" (when there is
  one), "sorting box". Plain language, no jargon, for a factory operator.
