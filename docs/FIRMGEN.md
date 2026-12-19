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


## LCD commissioning — diagnostic deployed, visual acceptance pending

- Change/reason: LCD_INVERT=0, BGR=1; existing offsets and rotation unchanged. LCD_DIAGNOSTIC selects a portable RGB565 frame with 1 px border, red TL/green TR/blue BL/yellow BR corners, axis marks and LCD TEST 1 label. Await a full-glass photo before geometry changes.
- Build repair: explicitly declare existing LEDC, RMT and SPI component dependencies for IDF v5.5; no machine logic, wiring or persistence changes.
- Evidence: clean/reconfigure and final build succeeded, no warnings reported. Image 880368 bytes; factory partition 3145728 bytes; remaining 2265360 bytes. Existing simulator suite: 494 checks, 0 failed.
- Flash/monitor succeeded on /dev/cu.usbmodem1101. Fresh boot: IDF v5.5, version daa205b-dirty, compile time Dec 17 2026 18:33:30, ELF SHA256 prefix b35e0347a. PickMate AP and web server started; no runtime fault detected during 15 seconds.
- User confirmed USB only, carrier detached. Keep detached until buzzer removal and PCB mapping pass.
- Visual acceptance PENDING: border, corners, wrapping/skew need user observation. No dependent task starts before that result. Disable LCD_DIAGNOSTIC to restore normal rendering; inversion=0 is the documented correction.

### LCD trial 2 — slower SPI

- User observed slanted lines in the diagnostic frame; images were not viewable through the chat file reader. Original geometry is not accepted.
- Change only SPI clock from 20 MHz to 4 MHz using LCD_SPI_HZ in pins.h. Offsets, rotation and framebuffer remain unchanged. This tests transfer timing as a possible cause, not a proven diagnosis; row-address geometry remains another candidate.
- Syntax check, build, flash and 10 s monitor succeeded. Fresh boot ELF SHA256 prefix f69486134; AP and web server started, no runtime fault detected.
- Await user comparison: straight versus still-slanted lines. Carrier remains detached. If unchanged, investigate address-window dimensions/rotation rather than treating this trial as a fix.

### LCD trial 3 — explicit row windows

- Trial 2 result: user reports lines still slanted at 4 MHz. Lower clock did not resolve the symptom.
- Change: send each framebuffer row with its own one-row address window instead of relying on the full-frame auto-wrap. Keep offsets, rotation, colours and 4 MHz clock unchanged. This distinguishes full-frame row wrapping from remaining coordinate/rotation errors; it is not yet a proven fix.
- Build, flash and 10 s monitoring passed; fresh ELF SHA256 prefix 60e60bada. AP/web started. Await user observation of straight versus slanted lines and corner placement. Carrier remains detached; no progression to pin remapping.

### LCD visual acceptance

- User reported straight lines after explicit row-window transfers, then confirmed all corners/edges correct and accepted the LCD test. White border between red/green and red/blue was explained as intentional.
- Accepted profile: LCD_INVERT=0, LCD_BGR=1, LCD_FLIP=0, X offset 1, Y offset 26, SPI 4 MHz, explicit one-row windows. No offset/rotation correction was needed in this trial. Full-frame transfer was associated with slant; the exact controller cause is not established.
- Hardware evidence: user visual acceptance of the diagnostic geometry, not just serial output. Normal operator screens remain to be accepted later. Keep diagnostic enabled for now and carrier detached until commissioning interlock, buzzer removal and PCB v2 mapping are validated.
- Next isolated task: commissioning interlock to refuse obsolete order execution and prevent unrequested actuator movement. No pin remapping or buzzer removal folded into that task.

### PCB v2 commissioning image — flashed, runtime NOT established

- Applied M2 IN1..4=9/8/7/6, added M3=2/1/4/5, IR1/2=17/18, reserved IR3=37 without enabling it. Removed physical buzzer output. Accepted LCD profile retained.
- Board core refuses normal orders/start/resume and does not request startup servo positioning. Bounded m1/m2/m3 jogs allow +/-512 half-steps; page buttons request +/-256. Stop releases all steppers. M2/M3 temporarily share existing strip settings; independent belt configuration remains owed. Added webapp/motor-test.html. No persistence layout change.
- Host regression: 494 checks passed; these existing scenarios do not verify the new board commissioning branch. WASM rebuild FAILED because wasm32-wasi standard headers/sysroot are missing; browser demo not refreshed and must not be claimed current.
- Syntax check passed; target build and flash succeeded. Post-flash capture had only 3 lines; reset monitor captured none; subsequent detect got no ESP32 reply. Runtime safety and actuator functionality are NOT established. Do not connect carrier or motors until boot is recovered and interlock checked. Need user USB-only reset/bootloader recovery before continuing. No claim of completed v6 logic or accepted actuator tests.

### Live commissioning LCD

- User confirmed motor-test page opens after reconnecting USB, establishing AP/web availability for the previous image.
- Replaced calibration frame with portable MOTOR TEST view: A/B/belt commanded busy state, non-consuming active-level readings from IR1/IR2 and current IP. Refresh remains 150 ms. Busy indicators report commanded motion, not measured shaft motion; IR values are not screw counts. No order-progress claim is made.
- Preserved accepted row-window geometry. Added read-only callback accessor without reinitialising hardware. No core or persistence change in this LCD task.
- Syntax/build/flash passed; fresh boot SHA256 prefix f39cc78bf; AP/web (6 assets) and client DHCP observed, no runtime fault detected in 12 s. Physical LCD readability and actuator idle safety still require user acceptance.

### M1 physical test result

- User selected “Report M1 works both ways” after instructions for isolated +/-256 half-step tests on motor-test.html. Dropper A forward/backward movement is user-observed.
- Coil LED release and Stop behaviour were not separately reported; remain pending rather than inferred from shaft motion. M2, M3 and servo physical tests remain pending. Next isolated test: M2 forward/backward.

### Actuator commissioning report

- User reports M1, M2, M3 and sorting servo all working on the commissioning image. This establishes user-observed actuator operation, not exact dispensing, sensor counting, Stop timing or idle coil release (not separately reported).
- User requests final v6 order firmware. Before implementing order logic, IR3 purpose must be resolved as originally agreed; no final order acceptance is claimed.

### V6 choices and exit-sensor validation checkpoint

- User chooses IR3 unused. Initial dedicated magazines: A=M4x16 mm, B=M4x12 mm; future assignments must remain editable. Portal/LCD must show selected source and count/target. Full v6 order implementation remains pending.
- Sensor checkpoint deployed: independent channel totals since boot on LCD, release-to-rearm edge counting, ISR/task count accesses protected with matching critical-section lock. Removed fixed 250 ms blind interval. A held-active input does not repeatedly count and an active-at-start input must release first. Shared editable irLow polarity still applies; independent polarity/filter tuning remains work owed. This is raw edge validation, not a validated screw classifier.
- LCD bottom line now shows A/B cumulative edges rather than IP. Sampling does not consume order events. IR3 remains disabled.
- Syntax, build, flash and 12 s monitor passed, ELF prefix 1f5f77a0f. AP/web startup observed. Await physical ten-pass-per-channel, held-object and channel-isolation tests before enabling exact-count orders. No new host test evidence claimed.

### V6 integration in progress — NOT deployed

- User explicitly deferred sensor bench acceptance until after integrated firmware; sensor checks remain pending, not passed.
- Working sources now contain draft v6 selected-dropper counting, explicit Start, independent belt settings, timed clearance, pause/abort and selected-source API/LCD fields. Candidate version 0.6.0-candidate. IR3 unused. Initial clearance 15000 ms per source is uncalibrated, no-flow 10000 ms, quiet interval 600 ms. Fresh inventory M4x16/M4x12 starts at zero; enter actual stock.
- PM03 storage uses separate NVS key state_v6, preserving original state key for rollback but NOT migrating its stock/history into the candidate. Browser demo fallback explicitly disabled because WASM tooling is unresolved. Simulator physical model is still prototype-based; do not claim parity.
- Target syntax checks and build pass. Existing simulator test run FAILED with prototype assumptions and then a null-dependent segmentation fault after expected old default SKUs were absent. This is a blocking integration result, not 494 passing checks. V6 test/model adaptation and safety review remain outstanding.
- No integrated v6 image flashed. Board remains on sensor-validation checkpoint (ELF prefix 1f5f77a0f). Do not flash current build as final firmware until host-model/regression and persistence/control review are resolved.

### V6 candidate deployed — acceptance pending

- Integrated build/flash/15 s monitor succeeded: PickMate 0.6.0-candidate, ELF SHA256 prefix 0d2bc6bd7. AP/web ready. Sensor bench checks deferred at user's explicit request, not passed.
- Replaced obsolete pocket-based test scenarios with v6 scenarios: 144 checks passed, including A/B quantities 1/2/10, explicit Start, physical simulated box quantities, no-flow stop, pause/abort, limits, persistence round-trip and API checks. This is a narrower suite than the historical 494 checks, not equivalent coverage. JavaScript syntax check passed. Simplified simulator does not establish partial-move physics or callback concurrency safety.
- Candidate starts with zero stock for M4x16 (A) / M4x12 (B). Set actual stock before ordering. Settings include independent belt drive, A/B clearance (initially 15000 ms, UNCALIBRATED), no-flow 10000 ms, quiet 600 ms. Explicit Start needed for each order. No IR3 or downstream counts; results use unverified for timed delivery. Old state remains in original NVS key; candidate uses state_v6 with fresh stock/history, no automatic legacy migration.
- Still pending: sensor/physical batch tests, belt calibration, durable interruption reconciliation, complete portal wording cleanup, independent stable pulse filtering, motion error contract/race validation, browser WASM parity (demo fallback disabled), legacy migration. Do not describe this as release-qualified final firmware.

### Qualified counting, recovery and concurrent belt candidate

- User reported M1 stopping on IR touch for target 4, and requested 2–3 s no-flow reverse/forward recovery plus concurrent conveyor with 10 s post-target tail. Root cause of that specific physical stop was not captured; raw-edge chatter was a candidate, not a measured diagnosis.
- Core now qualifies sampled sensor levels: default 2 ms stable active and 5 ms stable clear before rearm. Initial active requires release; held active counts once. Actual resolution is the 5 ms tick and missed shorter pulses remain a limitation. Raw ISR totals are diagnostic only. No timestamped edge queue/overflow contract has been added.
- Belt runs during dispensing/recovery and for configurable 10000 ms after target; only selected dropper stops at target. No-flow 2500 ms triggers reverse64 / settle100 ms / forward64 at 5 rpm, max3 attempts per order, then fault stops all. Counts retained during recovery; repeated physical crossing of one screw remains unvalidated. Fixed attempt limit of3 is not yet a setting. Pause/abort stop all.
- PM04 adds six settings. ESP loader migrates exact-length PM03 config/data in memory, preserving stock/history and unrelated tuning while applying requested new no-flow/tail values. Migration durability and failure injection not tested. Native/browser legacy migration still owed.
- Existing 144 v6 host checks and JS syntax pass; these do NOT specifically establish target4 held-level, recovery boundaries, bounce or timer wrap, which remain tests owed. Target build/flash/15 s monitor passed. Fresh ELF prefix110a1a62c; saved data loaded, AP/web ready. No physical acceptance yet.
- New tuning exposed on portal; recovery and tail shown on portal/LCD. Motor-test page retained. Outstanding broader issues from prior candidate remain, including power-loss reconciliation, timer callback race/error handling, WASM parity and sensor sampling throughput validation.

### Empty-magazine rotation observation

- User reports both M1 and M2 rotate smoothly after the bounded forward/backward manual test instructions with empty magazines. This is visual unloaded rotation evidence, not measured RPM, torque, current or load calibration.
- USB detect succeeded on /dev/cu.usbmodem1101; passive 15 s serial capture returned zero lines. No automatic motor command or instrumented motion telemetry was executed from this chat.
- No-flow recovery remains enabled as chosen by user. Manual jogs do not exercise recovery. Empty-magazine order recovery timing, three-attempt stop, loaded counting and ten-second conveyor tail remain physical checks owed.
