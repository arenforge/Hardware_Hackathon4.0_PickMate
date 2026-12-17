# PickMate

**You type the number, it picks exactly that.**

Team Proto_Forge, Hardware Hackathon 4.0, problem 09 (automated packaging for mass production).

PickMate counts M4 screws into a box. The magazine is made for the M4 diameter and takes any
length; the screw list starts with the two the team has, M4 × 10 mm and M4 × 25 mm. A drum
with 6 grooves drops one screw at a time onto a 3D-printed link strip. The strip carries each
screw past two IR sensors, so every screw is counted twice, and drops it into the box. If the
two counts disagree, the buzzer sounds and the order is flagged for a recount. The machine
fills one box: when an order is done you take the screws out and press **The box is emptied**
before the next order starts. (A box with up to 4 bays on a servo is still supported: set
**Boxes to fill** under Machine.) You run it from a
web page that the ESP32-S3 serves over its own Wi-Fi.

![PickMate v6 CAD render](hardware/cad/pickmate-v6-render.png)

**Hardware v6 (current):** two slim droppers, an IR sensor at each exit, a 200 mm cardboard belt
and a sorting box on a servo, all driven from carrier PCB v2 with the Glyph S3 Lucid. CAD, the
KiCad project, Gerbers and the parts list are in [`hardware/`](hardware/README.md). The firmware
described below (v0.1) was written for the earlier drum-and-strip prototype; it is being reworked
for v6 in FirmGen ([what changes](docs/FIRMGEN.md)).

## Who it is for

Small workshops and assembly lines that pack fasteners by count: kits, spare-part bags, boxes for
a production run. Counting by hand is slow and error-prone, and weighing fails for short screws
and mixed lengths. PickMate counts every screw twice and flags any box where the counts disagree.

## Demo and FirmGen

| | |
| --- | --- |
| Demo video (1-2 min) | *link to add* |
| FirmGen plan and iteration history | screenshots in [`docs/firmgen/`](docs/firmgen/) |
| FirmGen chat export | [`docs/firmgen/`](docs/firmgen/) |

## What is in this folder

| Folder | What it is |
| --- | --- |
| `webapp/` | The web page: choose a screw and a quantity, watch the line, see orders and stock, set up the machine. Plain HTML, CSS and JavaScript, no build step. |
| `firmware/components/pm_core/` | The machine logic and the HTTP API in plain C. No ESP32 code in it, so it runs anywhere. |
| `firmware/main/` | The ESP32-S3 part: pins, motor and servo drive, sensors, Wi-Fi, web server, flash storage. |
| `firmware/sim/` | The same logic on a laptop: tests, a simulator that serves the web app, and the browser demo build. |
| `firmware/prebuilt/` | A ready firmware image, if you only want to flash. |
| `tools/` | Small build scripts (pack the web app into the firmware, pack the demo for the browser, make the LCD font). |
| `docs/` | Wiring and first run (`WIRING.md`), the HTTP API (`API.md`), the firmware work list for v6 (`FIRMGEN.md`), FirmGen evidence (`firmgen/`). |
| `hardware/` | The v6 CAD render, carrier PCB v2 (KiCad project, Gerbers, schematic, BOM, renders). |

## Try it without the board

There are three ways, from quickest to most real.

1. **Open `webapp/index.html` in a browser.** With no board to talk to, the page starts a demo:
   the real firmware logic, compiled for the browser, driving a pretend machine. Use the dark green
   **Test bench** tab to empty the magazine, make IR 2 miss screws, or speed time up.

2. **Run the laptop simulator.** Same logic, but served over HTTP exactly like the board will:

   ```bash
   cd firmware/sim
   make run
   ```

   Then open http://localhost:8080. Other phones and laptops on the same Wi-Fi can open
   `http://<your-laptop-ip>:8080`. Add `--state pickmate.dat` to keep stock and orders between runs.

3. **Run the tests.** 15 scenarios, 494 checks, each comparing what the firmware believes with
   what really fell into the pretend box:

   ```bash
   cd firmware/sim
   make test
   ```

## Put it on the board

The board is the PCB Cupid Glyph S3 Lucid (ESP32-S3 with a small LCD and an RGB light on it).
Wiring is in [docs/WIRING.md](docs/WIRING.md).

**With ESP-IDF (5.x):**

```bash
cd firmware
idf.py set-target esp32s3
```

```bash
idf.py build flash monitor
```

If the board is not detected, hold BOOT while plugging in the USB cable.

**With FirmGen:** open the `firmware/` folder as an existing ESP-IDF project for the ESP32-S3,
from a path with no brackets in it (ESP-IDF cannot build in a folder whose path contains `(` or `)`).

**Without building:** flash `firmware/prebuilt/pickmate-esp32s3.bin` at address `0x0`:

```bash
python -m esptool --chip esp32s3 write_flash 0x0 firmware/prebuilt/pickmate-esp32s3.bin
```

## Use it

1. Power the board. It creates a Wi-Fi network called **PickMate** (password `pickmate81`,
   change both in `firmware/main/pins.h`). Up to 8 phones or laptops can join.
2. Join it and open **http://192.168.4.1**. The board's LCD shows the network name and this
   address, and during a pick the live count.
3. Under **Machine** you can also let the board join your own Wi-Fi. Its own network stays on.
4. Pick a screw, type a quantity, press **Add to queue**. Watch **Live line**.

To reach the board as `http://pickmate.local`, add the mDNS component once and rebuild
(needs internet): `idf.py add-dependency "espressif/mdns"`.

## How the counting works

- The drum turns one groove (60°) per screw. The strip then moves one pocket.
- The firmware remembers which pockets should hold a screw. When a pocket reaches IR 1 and
  nothing is seen, that groove was empty, so the drum drops one more. The order ends only
  when IR 1 has counted exactly the number asked for.
- IR 2, a few pockets later, counts again. If IR 1 and IR 2 differ, the order is marked
  "Sensors disagree" and the buzzer gives three long beeps.
- Several empty grooves in a row mean the magazine is empty or jammed. The machine stops, beeps,
  and waits for **Resume**.
- A sensor mounted one pocket early or late is tolerated. Stock, settings and the last 32
  orders are saved in flash.

## What has and has not been checked

- Checked here: the 460 logic checks pass; the web app was run in a real browser against the
  laptop simulator and as the browser demo, on desktop and phone sizes; the firmware builds for
  the ESP32-S3 with ESP-IDF 5.5 (842 KB, no warnings).
- Not checked: nothing has run on the real board or the real mechanism yet. Expect to adjust
  directions, speeds, bay angles and sensor positions on the first run. `docs/WIRING.md` walks
  through that.
- The look started from onlyscrews.in (its layout, body font Assistant and page width) and then
  went its own way: a white page with one bright green accent, a deep green status bar, rounded
  panels and steel screws. The logo and large numbers use League Spartan. Both fonts are under
  the SIL Open Font License and are stored in
  `webapp/fonts/`, so the page looks right with no internet.
