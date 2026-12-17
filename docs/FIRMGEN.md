# Firmware work for FirmGen

The firmware in `firmware/` (v0.1) was written for the first prototype: one drum, a link strip and
two IR sensors. The machine is now v6 with carrier PCB v2 (see [`hardware/README.md`](../hardware/README.md)).
This file lists what the firmware has to change, and what is already known from the real board.

## Already known from the board (17 Dec)

- The Glyph S3 Lucid boots the v0.1 firmware: the Wi-Fi network "PickMate" comes up at
  http://192.168.4.1 and the web app is served.
- LCD colours: with `LCD_INVERT 1` the picture is a photo negative. **`LCD_INVERT` must be 0.**
  `LCD_BGR 1` gives the right red/blue order.
- LCD position: with `LCD_X_OFFSET 1`, `LCD_Y_OFFSET 26` and MADCTL 0x60 (landscape), the picture
  appears about 40 px to the right and wraps round the left edge, and may also be skewed. The
  correct offsets or rotation are not yet found. Draw a test frame (a 1 px border, coloured corners)
  and fix this first.
- ESP-IDF cannot build inside a folder whose path contains `(` or `)`: one of its build steps runs
  through `/bin/sh` without quoting. Work from a path without brackets.

## Pin map: PCB v2 compared with `firmware/main/pins.h`

| Function | PCB v2 | `pins.h` now | Change |
| --- | --- | --- | --- |
| Dropper A stepper M1, IN1..IN4 | 13, 14, 15, 16 | drum 13, 14, 15, 16 | rename only |
| Dropper B stepper M2, IN1..IN4 | 9, 8, 7, 6 | strip 6, 7, 8, 9 | order is reversed: IN1 is 9 |
| Conveyor stepper M3, IN1..IN4 | 2, 1, 4, 5 | none | new |
| Sorting servo | 10 | 10 | same |
| IR1 (exit A) | 17 | 1 | move |
| IR2 (exit B) | 18 | 2 | move |
| IR3 | 37 | 18 (optional drop sensor) | move |
| Buzzer | not on the PCB | 17 | remove, or move to a free pin |
| LCD | 35, 36, 21, 12, 42, 41 | same | same |
| NeoPixel | 33 (on the Lucid) | 33 | same |

## What changes in the machine logic

- **Two droppers instead of one drum.** Each dropper (M1, M2) releases screws onto the belt, and the
  FC-51 at its exit (IR1, IR2) counts each screw as it leaves. The v0.1 logic, which expects pockets
  on a strip passing two sensors in a row, has to become: run a dropper until its exit sensor has
  counted the number asked for.
- **Belt (M3)** carries screws to the sorting box. It needs its own speed and direction settings.
- **Sorting box + servo**: the v0.1 `bayCount` / servo bay code can be reused for the box positions.
- **IR3**: wired on the PCB but not shown in the v6 render. Decide its job, for example confirming
  screws arriving at the box.
- Keep these rules from v0.1: machine logic stays in `components/pm_core` with no ESP-IDF code
  (hardware goes through `pm_hal_t`), all pins live only in `pins.h`, the laptop simulator and tests
  in `firmware/sim` keep passing, and the board, simulator and web app answer the same HTTP API
  (`docs/API.md`).
- Power is one 5 V 2 A supply. Never 12 V. Turn all stepper coils off when a motor is idle.

## Board facts

Glyph S3 Lucid (PCB Cupid): ESP32-S3, 8 MB flash, no PSRAM, built-in 160 x 80 ST7735 LCD,
NeoPixel on GPIO 33, programmed over its own USB-C (native USB Serial/JTAG). Three on-board buttons
whose GPIOs are not published: candidates to probe are 3, 11, 34, 38, 39, 40, 45, 46, 47, 48
(minus any the PCB now uses).
