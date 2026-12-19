# PickMate chat artifacts and handover

## Status

The deployed firmware is **0.6.0-candidate**, not release-qualified final firmware. Latest observed boot ELF SHA256 prefix: `110a1a62c`. ESP-IDF v5.5. Native USB `/dev/cu.usbmodem1101` at last successful detection. Last deployment built/flashed and captured AP/web startup with saved data loaded. No board was reflashed to create this report.

## Artifact index

Paths below are relative to the repository root.

| Artifact | Location |
| --- | --- |
| Detailed chronological changes, experiments and acceptance | `docs/FIRMGEN.md` |
| This handover and evidence index | `docs/firmgen/CHAT_ARTIFACTS.md` |
| Coding guideline | `docs/CODING_GUIDELINE.md` |
| PCB v2 wiring and assembly | `hardware/README.md` |
| PCB top / bottom | `hardware/pcb/images/PickMate_PCB_v2_top.png`, `PickMate_PCB_v2_bottom.png` |
| Schematic | `hardware/pcb/Docs/PickMate_schematic.pdf` |
| Fabrication archive | `hardware/pcb/PickMate_Gerbers.zip` |
| Portable control logic and shared HTTP API | `firmware/components/pm_core/` |
| ESP hardware, network, display and persistence | `firmware/main/` |
| GPIO definitions | `firmware/main/pins.h` |
| Operator portal | `webapp/index.html`, `webapp/js/app.js` |
| Retained bounded actuator test page | `webapp/motor-test.html` |
| Native simulator and regression tests | `firmware/sim/` |
| Latest local build outputs, if retained | `firmware/build/` (generated, not a source artifact) |

The checked-in `firmware/prebuilt/` image has not been established as the latest candidate. Do not treat it as the deployed firmware without comparing identities.

## Approved machine configuration

- Dedicated magazine A: M4 x 16 mm, M1, exit IR1.
- Dedicated magazine B: M4 x 12 mm, M2, exit IR2.
- M3 conveyor to servo-selected sorting box.
- IR3 unused; no independent box-arrival verification.
- PCB v2: M1 IN1..4 13/14/15/16; M2 9/8/7/6; M3 2/1/4/5; servo10; IR1/2/3 17/18/37; NeoPixel33. Source wiring remains in pins.h.
- 5 V supply only, documented 2 A arrangement; no buzzer. Stepper coils intended to release at idle.
- Detected silicon reports 4 MB flash/2 MB PSRAM, unlike initial 8 MB/no-PSRAM documents. Existing 4 MB partition configuration retained; no EV-board pin mapping imported.

## Implemented candidate behavior

- Explicit Start for each order; one selected dropper.
- Stable-level exit qualification, release-to-rearm. Initial active input must release first. Defaults: 2 ms active, 5 ms clear, sampled by 5 ms machine tick; shorter pulses may be missed.
- Target count stops the selected dropper; unexpected/extra events fault rather than silently pass.
- M3 operates during dispensing and recovery, then defaults to a 10000 ms tail after target.
- No flow for 2500 ms: reverse64 half-steps, pause100 ms, forward64 at 5 rpm; maximum3 recovery attempts, then fault. Count retained. No torque/stress measurement exists.
- Portal/LCD show selected source, count/target, recovery and belt countdown; test page retained. Some old portal wording still needs correction.
- PM04 extends settings; exact-length PM03 board migration preserves sections and applies requested no-flow/tail defaults. Legacy PM02 state remains separately stored, not automatically migrated into v6. Power-failure durability is not validated.

## Evidence actually obtained

| Area | Evidence / limit |
| --- | --- |
| LCD geometry | User accepted all corners/edges after per-row window transfers. Invert0, BGR1, flip0, offsets1/26, SPI4MHz. Slower SPI alone had not removed slant. |
| Actuators | User reports M1/M2/M3 and servo working. Later reports M1/M2 smooth with empty magazines. Not a measured RPM/current/torque baseline. |
| Target build | Latest build and deploy succeeded; no warnings reported by returned build diagnostics. |
| Startup | Fresh boot `110a1a62c`, version0.6.0-candidate, saved data loaded, AP/web ready. |
| Host tests | Latest existing v6 suite:144 checks,0 failed. These do not specifically prove new recovery boundaries, quantity4 held-level behavior, wraparound or HAL concurrency. |
| Historical tests | Prototype suite once passed494 checks. It later failed/crashed after changed defaults; replaced with narrower v6 scenarios. Do not present494 as current coverage. |
| JS | Node syntax check passed during candidate validation. Not browser interaction testing. |
| Browser WASM | Build blocked by missing WASI headers/sysroot. Demo fallback disabled to avoid stale prototype behavior. |
| Sensor correctness | Deferred by user until integrated flash; not accepted. Target4 early stop was reported; specific physical cause was not captured. |
| Empty no-flow order | Not yet observed. Manual unloaded jogs do not establish recovery behavior. |
| Conveyor tail | Implemented; physical10-second verification pending. |

## Pending acceptance and engineering work

1. Verify quantity4: one held detection produces1/4, four separated actual screws reach4/4. Check both exits, bounce, initial blockage and polarity.
2. Verify automatic reverse/forward, attempt limit, Stop/Pause and coil release; do not manually restrain moving machinery.
3. Verify concurrent belt/dropper operation on5V supply without brownout and tail duration from final count. Calibrate physical transport separately.
4. Assess recovery double-crossing: one screw passing the exit repeatedly is not distinguishable from unique pieces by a digital IR alone.
5. Add/execute recovery threshold, counter-wrap, event-loss, motor-failure and callback-race coverage. Current simple simulator does not establish those properties.
6. Complete robust power-loss/interrupted-batch reconciliation and persistence failure handling; validate migration with real saved data.
7. Complete portal/API wording and magazine management, restore validated browser/native parity and WASM build.
8. Measured shaft RPM, current or load require external instruments; cannot infer them from commanded steps.

## Access

- Wi-Fi SSID: PickMate. Password is configured in `firmware/main/pins.h` (not duplicated in this report).
- Operator portal: http://192.168.4.1
- Motor test: http://192.168.4.1/motor-test.html
- Host regressions: `make -C firmware/sim test`.
- Use ESP-IDF v5.5 and existing project root `firmware/` for builds; no flash erase is required for normal deployment.

## Full chat and visual artifacts

This report is an authored summary, **not a verbatim conversation export**. Export the actual chat through the Home screen's **Export Chat** button and save it under `docs/firmgen/`. Capture task-list and build/deploy UI screenshots there if required for submission. No such exported transcript/screenshots were established by the workspace search in this turn.

For the generated design specification use **Artifacts > Design Doc**; review the Firmware Topology diagrams first. This report does not fabricate generated diagrams or a design document. Source API documentation can be generated separately; its existence does not establish hardware acceptance.
