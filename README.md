# PickMate

**You type the number, it picks exactly that.**

Team Proto_Forge, Hardware Hackathon 4.0, problem 09 (automated packaging for mass production).

PickMate counts screws into a box. It has two magazines, A and B, each loaded with one size of
screw: M4 × 10 mm in A and M4 × 25 mm in B. On a web page you choose a magazine and type a number. That magazine's dropper releases screws one at a time, an IR sensor at its exit counts
each one as it leaves, and a belt carries them to the box. The dropper stops as soon as the count
reaches your number. The box can be a single box, or a sorting box that a servo turns so every
order lands in its own section. One ESP32-S3 board runs all of it and serves the web page over
its own Wi-Fi.

![PickMate v6 CAD render](hardware/cad/pickmate-v6-render.png)

## Where everything is

| What | Where |
| --- | --- |
| PCB source (KiCad) | [`hardware/pcb/KiCad/`](hardware/pcb/KiCad/) |
| PCB Gerbers | [`hardware/pcb/Gerbers/`](hardware/pcb/Gerbers/), zipped as [`PickMate_Gerbers.zip`](hardware/pcb/PickMate_Gerbers.zip) |
| PCB schematic and layout (PDF) | [`hardware/pcb/Docs/`](hardware/pcb/Docs/) |
| CAD: STEP files of the printed parts | [`hardware/cad/3d-print/STEP/`](hardware/cad/3d-print/STEP/) |
| CAD: STEP and DXF of the laser-cut parts | [`hardware/cad/laser/single_parts/`](hardware/cad/laser/single_parts/) |
| CAD: STL files for printing, cutting sheets, part list | [`hardware/cad/`](hardware/cad/README.md) |
| Firmware source | [`firmware/`](firmware/) |
| Web page served by the board | [`webapp/`](webapp/) |
| Wiring and parts list (BOM) | [below](#hardware-wiring-and-parts), in full in [`hardware/README.md`](hardware/README.md) |
| FirmGen chat export, task-list screenshots | [`docs/firmgen/`](docs/firmgen/) |
| Photos and screenshots | [`docs/photos/`](docs/photos/), shown [below](#photos) |
| Demo video (1-2 min) | *link to add* |

## The problem, and who it is for

Small workshops and assembly lines pack fasteners by count: kits, spare-part bags, boxes for a
production run. Counting by hand is slow and goes wrong, and weighing fails for short screws and
mixed lengths. PickMate counts each screw as it leaves the magazine, stops on the number asked
for, flags any order where the count went wrong, and keeps a record of every order and of the
stock in each magazine.

## Demo and FirmGen

| | |
| --- | --- |
| Demo video (1-2 min) | *link to add* |
| FirmGen task list: the plan and its iterations | *screenshots to add* in [`docs/firmgen/`](docs/firmgen/) |
| FirmGen chat export | *to add* in [`docs/firmgen/`](docs/firmgen/) |
| The work list given to FirmGen, then FirmGen's own log of every change and board test | [`docs/FIRMGEN.md`](docs/FIRMGEN.md) |
| FirmGen's handover: status, evidence, open work | [`docs/firmgen/CHAT_ARTIFACTS.md`](docs/firmgen/CHAT_ARTIFACTS.md) |
| FirmGen's generated firmware design specification, with its wiring, architecture, state-machine and sequence diagrams | [`firmware/docs/design/firmware-design-spec.md`](firmware/docs/design/firmware-design-spec.md) |

The firmware started as a version for an earlier prototype (one drum, a link strip, two sensors in
a row) that had been tested only in the laptop simulator. Bringing it up on the real board and
rebuilding it for this machine was done in FirmGen, one tested step at a time:

- **LCD bring-up in three trials.** Colour inversion off; a slower SPI clock did not straighten a
  slanted picture; sending each row with its own address window did.
- **Carrier PCB v2 pin map**, the belt motor added, the buzzer removed.
- **A motor test page and a live status screen** to check each motor, the servo and both sensors
  on the bench before any order could run.
- **The order logic for this machine:** an explicit Start, counting at the exit sensor of the
  magazine in use, the belt running alongside and for 10 seconds after the last screw.
- **Freeing a stuck screw** by backing the dropper up and going forward again, with a limit.
- **Saved data carried over** when the settings grew, and the simulator and its tests rebuilt
  for two droppers and a belt.

## Photos

*Photos of the finished machine and of the team: to add here.*

The page the board serves, shown here running against the laptop simulator:

| Choose a magazine and a number | Counting, live |
| --- | --- |
| ![The Pick page](docs/photos/web-1-pick.png) | ![An order being counted](docs/photos/web-2-counting.png) |

| Order done | Testing each motor and sensor |
| --- | --- |
| ![The order is done](docs/photos/web-3-done.png) | ![The Machine page](docs/photos/web-4-machine.png) |

Progress on the board:

| The Glyph S3 Lucid | LCD bring-up, first trial: the slanted picture that took three trials in FirmGen to fix |
| --- | --- |
| <img src="docs/photos/board-glyph-s3-lucid.png" width="280" alt="The Glyph S3 Lucid board"> | <img src="docs/photos/lcd-bring-up-first-trial.jpeg" width="280" alt="The LCD test picture, slanted"> |

## How it works

### The machine

| Part | What it does |
| --- | --- |
| Magazine A and magazine B | Each holds one size of screw above its own dropper. |
| Two droppers, each on a 28BYJ-48 stepper (M1, M2) | Turn to release screws one at a time. |
| An FC-51 IR sensor at each dropper exit | Sees every screw that leaves. This is where the count is taken. |
| A 200 mm belt of taped cardboard on printed rollers, on a third 28BYJ-48 (M3) | Carries the screws to the box. |
| A sorting box on an MG90S servo | One box, or up to 4 sections; the servo turns the right section under the belt. |
| Carrier PCB v2 with the Glyph S3 Lucid plugged in | The ESP32-S3, its LCD and RGB light, and a header for every motor and sensor. |
| Three ULN2003 driver boards, one 5 V 2 A USB-C supply | Drive the steppers. Nothing on the machine uses more than 5 V. |

### How the counting works

1. **Start.** Before anything moves, the firmware checks that a magazine holds the screw you
   asked for, that the stock list has enough, that a box section is empty, and that nothing is
   sitting in front of either exit sensor.
2. **The servo puts the right section of the box under the belt.** Then the dropper and the belt
   start together.
3. **Every screw is counted as it leaves.** Only the sensor of the magazine in use counts. A
   screw that stays in front of the sensor counts once: the sensor has to be clear again before
   the next one can count. Each count also takes one off that magazine's stock. The firmware
   learns what each sensor reads when nothing is there, while the machine is idle, so it does
   not matter which way round a sensor module switches.
4. **The dropper stops the moment the count reaches your number.** The belt keeps running for
   10 seconds (a setting) to carry the last screws to the box. Then every motor switches off and
   the order is saved.
5. **A stuck screw.** If no screw is counted for 2.5 seconds, the dropper shakes: a little back,
   a little forward, twice by default (a setting), and the count is kept. A screw coming out
   clears the tries. After three tries in a row with still nothing, the machine stops and says
   the magazine is empty or jammed.
6. **A count that should not happen.** If the other magazine's sensor sees something, or a screw
   arrives after the number was reached, or while the order is paused, every motor stops and the
   page asks for a recount. That order is recorded as stopped early, never as correct.
7. **Without a sensor.** A magazine whose sensor is missing or broken can be set to run without
   it. It then counts one screw for every groove of the dropper that has turned past, and still
   stops on your number. Nothing checks that a screw really fell, so a stuck screw goes unnoticed.
   The page offers this switch when a sensor blocks the start.
8. **Pause, Resume, Stop.** Pause stops the motors and keeps the count, and Resume carries on
   from there. Stop ends the order and records what was counted so far.

Stepper coils are switched off whenever a motor is idle, so one 5 V 2 A supply is enough. Stock,
settings, the last 32 orders and the last 16 stock changes are saved in flash a few seconds after
they change, and loaded again at power-up. Flashing new firmware keeps them. If a saved setting
is ever out of range, only that setting goes back to its default.

### What the board itself shows

The LCD shows the Wi-Fi name and the address to open, then the live count with the magazine in
use, the belt countdown and any attempt to free a stuck screw. The RGB light is green when ready
or running, amber when waiting or paused, and blinks red when the machine has stopped itself.

## Hardware: wiring and parts

Everything plugs into carrier PCB v2 (82 × 66 mm, 2 layers). The full description, assembly steps,
schematic, KiCad project and Gerbers are in [`hardware/`](hardware/README.md).

| Connector | Part | GPIO |
| --- | --- | --- |
| J1 | Dropper A stepper (M1), ULN2003 IN1 to IN4 | 13, 14, 15, 16 |
| J2 | Dropper B stepper (M2), ULN2003 IN1 to IN4 | 9, 8, 7, 6 |
| J3 | Belt stepper (M3), ULN2003 IN1 to IN4 | 2, 1, 4, 5 |
| J4 | Sorting box servo | 10 |
| J5 | IR sensor at exit A | 17 |
| J6 | IR sensor at exit B | 18 |
| J7 | Third sensor header (IR3): a spare that either magazine can be set to count with | 37 |
| J10 | USB-C breakout: 5 V 2 A in | power |
| on the Lucid | LCD | 35, 36, 21, 12, 42, 41 |
| on the Lucid | RGB light | 33 |

Every GPIO number lives in one file, [`firmware/main/pins.h`](firmware/main/pins.h).

| Parts | Cost |
| --- | --- |
| On the PCB: Glyph S3 Lucid, header strips, two 220 µF capacitors, an M7 diode, a USB-C breakout | ₹1,734 ([itemised](hardware/README.md#pcb-parts-1734)) |
| Off the PCB: three 28BYJ-48 steppers with ULN2003 boards, a servo, two FC-51 IR sensors, a 5 V 2 A USB-C adapter | not priced here |
| 3D-printed by the team: 15 parts, about 181 g (droppers, rollers, sorting box, brackets) | about ₹2,085 ([part list](hardware/cad/README.md#printed-parts)) |
| Laser-cut: two 3 mm MDF side plates, two 3 mm clear acrylic dropper covers | about ₹915 budgeted |
| A belt of taped cardboard | |

The CAD for every printed and laser-cut part is in [`hardware/cad/`](hardware/cad/README.md): STEP
files in [`3d-print/STEP/`](hardware/cad/3d-print/STEP/) and
[`laser/single_parts/`](hardware/cad/laser/single_parts/), with STL and DXF beside them.

## What is in this folder

| Folder | What it is |
| --- | --- |
| `webapp/` | The web page: choose a magazine and a number, watch the count, see orders and stock, test and set up the machine. Plain HTML, CSS and JavaScript, no build step. `motor-test.html` is a bare page for testing the motors on the bench. |
| `firmware/components/pm_core/` | The machine logic and the whole HTTP API in plain C. No ESP32 code in it, so it runs anywhere. |
| `firmware/main/` | The ESP32-S3 part: pins, stepper and servo drive, sensors, RGB light, LCD, Wi-Fi, web server, flash storage. |
| `firmware/sim/` | The same logic on a laptop: the tests, and a simulator that serves the web app. |
| `firmware/prebuilt/` | An image of the earlier prototype's firmware. It has the old pin map: do not flash it onto PCB v2. |
| `tools/` | Small build scripts (pack the web app into the firmware, make the LCD font). |
| `docs/` | The HTTP API (`API.md`), the work list given to FirmGen with its log of every change and test (`FIRMGEN.md`), the coding guideline given to FirmGen (`CODING_GUIDELINE.md`), FirmGen evidence (`firmgen/`). `WIRING.md` is the earlier prototype's wiring, kept for history. |
| `hardware/` | CAD for every printed and laser-cut part (STEP, STL, DXF), and carrier PCB v2 (KiCad project, Gerbers, schematic, BOM, renders). |

The logic sits in `pm_core` and reaches the hardware only through a small table of functions
(move a stepper, read a sensor, set the servo). That is why the same code runs on the board and
in the laptop simulator, why the tests can compare what the firmware believes with what really
fell into a pretend box, and why a different motor or sensor means changing one file.

## Try it without the board

1. **Run the laptop simulator.** The same firmware logic as the board, driving a pretend machine,
   and serving the same web page:

   ```bash
   cd firmware/sim
   make run
   ```

   Then open http://localhost:8080. Other phones and laptops on the same Wi-Fi can open
   `http://<your-laptop-ip>:8080`. The dark green **Test bench** tab lets you empty magazine A,
   make screws stick or make a sensor miss them, and speed time up. Stock, settings and orders are
   kept between runs in `firmware/sim/pickmate.dat`; delete that file to start fresh.

2. **Run the tests.** 280 checks, each comparing what the firmware believes with what really fell
   into the pretend box:

   ```bash
   cd firmware/sim
   make test
   ```

## Put it on the board

The board is the PCB Cupid Glyph S3 Lucid (ESP32-S3 with a small LCD and an RGB light on it),
plugged into carrier PCB v2. Assemble and check the PCB first: the steps are in
[`hardware/README.md`](hardware/README.md#assembly). Program through the Lucid's own USB-C port.

**With FirmGen:** open the `firmware/` folder as an existing ESP-IDF project for the ESP32-S3,
then build, flash and monitor from there.

**With ESP-IDF 5.5:**

```bash
cd firmware
idf.py set-target esp32s3
```

```bash
idf.py build flash monitor
```

If the board is not detected, hold BOOT while plugging in the USB cable. Keep the project in a
folder with no brackets in its path: ESP-IDF cannot build where the path contains `(` or `)`.

**First run on a new machine.** Open the web page (next section), go to **Machine**, and use
**Test the parts** with the magazines empty: keep each dropper and the belt running forward and
back for as long as you need (a running motor stops on Stop, and by itself after 2 minutes), move
the servo, and wave something in front of each sensor to see its light come on. If a motor turns
the wrong way, change its direction under **Settings** on the same page. No reflash is needed.

## Use it

1. Power the board. It creates a Wi-Fi network called **PickMate** (password `pickmate81`,
   change both in `firmware/main/pins.h`). Up to 8 phones or laptops can join.
2. Join it and open **http://192.168.4.1**. The board's LCD shows the network name and this
   address.
3. Under **Machine** you can also let the board join your own Wi-Fi. Its own network stays on.
4. On **Pick**: choose the magazine (A or B), type how many, press **Start picking**. If the stock
   list is short, the page asks how many screws are in that magazine.
5. Watch the count. The page shows which magazine is running, each screw as it is counted, any
   attempt to free a stuck screw, and the belt carrying the last ones to the box.
6. When it says the screws are in the box, take them out and press **The box is emptied, next
   order**. (With several sections switched on under **Machine**, the box turns to the next empty
   section instead, so you can run orders back to back.)

**Orders** lists every finished order, **Stock** holds the count for each magazine, and **Machine**
has a test for each motor and sensor, the Wi-Fi and every setting.

To reach the board as `http://pickmate.local`, add the mDNS component once and rebuild
(needs internet): `idf.py add-dependency "espressif/mdns"`.

### Settings you can change from the page

Anything that may need adjusting on the real machine is a setting under **Machine**, saved on the
board. None of them needs a reflash.

| Setting | What it is for | Default |
| --- | --- | --- |
| Screw types | Add, rename and remove screw types on the **Stock** page, 8 at most | M4 × 10 mm, M4 × 25 mm |
| What each magazine holds | Change the screw in magazine A or B on the **Stock** page | M4 × 10 mm in A, M4 × 25 mm in B |
| Magazine A counts with, Magazine B counts with | Which of the three sensor headers each magazine counts with, so a spare sensor can take over. Or no sensor: the magazine then counts by the turns of its dropper | IR1 (J5), IR2 (J6) |
| Screws released in one turn | How many screws a dropper lets go in one turn. Used only by a magazine running without a sensor | 6 |
| Speed and direction of each dropper and of the belt | Match the mechanism | 10, 12 and 12 rpm, forward |
| Keep the belt running after the last screw | Long enough for a screw to ride from the magazine to the box | 10 s |
| Try to free a screw after no count for | How long without a screw before the dropper backs up | 2.5 s |
| Shakes in one try, steps each way, and speed while freeing | How hard the dropper tries | 2 shakes of 64 steps each way at 5 rpm |
| Sections in use, and the angle of each | One box, or up to 4 sections of the sorting box | 1 section |

## Limitations

- **The count is taken at the magazine exit, not in the box.** Nothing senses a screw arriving, so
  the belt simply runs for a set time after the last one. The third sensor header (J7) could do
  this job; today it can only stand in for one of the exit sensors.
- **A sensor that is unplugged or unpowered reads as clear.** An order then starts, no screw is
  ever counted, and the machine stops after three tries. Set that magazine to run without its
  sensor.
- **A sensor cannot tell an empty magazine from a jam.** Both look like "no screws coming out", so
  after three tries the machine stops and asks a person to look.
- **Backing up to free a screw could count one screw twice** if it crosses the sensor again. This
  has not been measured on the real machine yet.
- **Two screws falling together are seen as one**, because the sensor sees one unbroken shape.
  The firmware relies on the droppers releasing one screw at a time; it cannot check that they did.
- **The sensors are read every 5 ms.** A screw that crosses the beam faster than that can be missed.
- **Stalls are found only through the count.** The stepper drivers give no feedback, so a motor
  that is blocked shows up as "no screws", not as a motor fault.
- **One magazine per order.** An order cannot mix the two screws.
- **A power cut in the middle of an order** is only partly handled: the box is marked as holding
  a stopped order, but that order's count is not in the history. Not tested on the machine.
- **No login.** Anyone who joins the PickMate Wi-Fi can run the machine.

## Scaling it up

What changes from the web page, with no reflash and no rebuild:

- **Screws.** Add a screw type, name it, keep its stock, remove it, and choose which screw type
  each of the two magazines holds.
- **Sensors.** Choose which sensor header each magazine counts with. A spare sensor on the third
  header takes over in a minute, a module that switches the other way round needs no setting,
  and a magazine can run with no sensor at all.
- **The mechanism.** Speeds, directions, steps per turn, the belt run, the shakes that free a stuck
  screw, the number of box sections and the angle of each.

What is fixed for now: the two magazines, A and B. A third needs new hardware, because carrier PCB
v2 uses every header pin of the Lucid: three
motor headers (two droppers and the belt), the servo, and three sensor headers. The firmware keeps
the machine logic apart from the pins, so the path to more magazines is more outputs, for example
an I/O expander or a second driver board, and one more entry in the hardware layer.

## What has and has not been checked

- Checked in the simulator: the 280 logic checks pass, and the web app was run in a real browser
  against the laptop simulator at laptop and phone sizes: a normal order, the stock prompt, pause
  and resume, stop, an empty magazine, a stuck screw, and several box sections.
- Checked on the board: the LCD picture, all three motors and the servo. `docs/FIRMGEN.md` records
  each test.
- Still open: counting real screws on the assembled machine, the 10-second belt run, and freeing a
  real stuck screw. The firmware calls itself `0.6.3-candidate` until those pass.

## The look of the page

The page started from the look of onlyscrews.in (its layout, body font Assistant and page width)
and then went its own way: a white page with one bright green accent, a deep green status strip,
rounded panels and steel screws. The logo and large numbers use League Spartan. Both fonts are
under the SIL Open Font License and are stored in `webapp/fonts/`, so the page looks right with no
internet.
