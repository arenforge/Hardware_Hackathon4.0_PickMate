# PickMate hardware

## The machine (v6)

![PickMate v6 CAD render](cad/pickmate-v6-render.png)

A 200 mm flat belt made of taped cardboard runs on 3D-printed rollers between two laser-cut side plates.
Two slim droppers, A and B, each driven by a 28BYJ-48 stepper (M1, M2), release screws onto the
belt. An FC-51 IR sensor at each dropper exit counts every screw that leaves. The belt (stepper M3)
carries the screws to a sorting box turned by a servo. Everything runs from one carrier PCB with
the Glyph S3 Lucid plugged in, plus three ULN2003 stepper driver boards.

The CAD files for every printed and laser-cut part are in [`cad/`](cad/README.md): STEP and STL for
the 15 printed parts, DXF and STEP for the MDF side plates and the acrylic dropper covers.

## Carrier PCB (v2)

| Top | Bottom |
| --- | --- |
| ![PCB v2 top](pcb/images/PickMate_PCB_v2_top.png) | ![PCB v2 bottom](pcb/images/PickMate_PCB_v2_bottom.png) |

82 x 66 mm, 2 layers, 1.6 mm FR4, ground pour on both layers, 4 x M3 mounting holes.

| Ref | Part | Connects to |
| --- | --- | --- |
| U1 | Glyph S3 Lucid on female headers (1x16 + 1x12), LCD side up | the controller |
| J1 | 1x6 header, Dropper A stepper (M1) | ULN2003: IN1 IN2 IN3 IN4 GND 5V |
| J2 | 1x6 header, Dropper B stepper (M2) | ULN2003 |
| J3 | 1x6 header, conveyor stepper (M3) | ULN2003 |
| J4 | 1x3 header, sorting servo | SIG 5V GND |
| J5 J6 J7 | 1x3 headers, IR1 IR2 IR3 | 3V3 GND OUT |
| J10 | 1x6 female header for the USB-C breakout (GB007) | 5 V 2 A input |
| C1 C2 | 220 uF 50 V | bulk capacitors for motor and servo surges |
| D1 | M7 diode | 5 V rail to the Lucid's 5V pin; stops the laptop USB from powering the motors while programming |

No resistors are needed: the ULN2003 boards, the servo and the IR modules carry their own.

### Pin map (what the PCB wires)

| Function | GPIO |
| --- | --- |
| Dropper A stepper M1, IN1..IN4 | 13, 14, 15, 16 |
| Dropper B stepper M2, IN1..IN4 | 9, 8, 7, 6 |
| Conveyor stepper M3, IN1..IN4 | 2, 1, 4, 5 |
| Sorting servo | 10 |
| IR1 / IR2 / IR3 | 17 / 18 / 37 |
| On-board LCD (do not reuse) | 35, 36, 21, 12, 42, 41 |

Program through the Lucid's own USB-C port (native USB). Set IN1..IN4 low whenever a stepper is
idle, so that the 5 V 2 A supply is enough.

### Design checks

- Every trace bend is 45°; a script found 0 sharp corners.
- Track widths: 0.8 mm for 5 V and GND, 0.5 mm for 3V3, 0.3 mm for signals.
- DRC: 0 unconnected pads, 0 clearance errors, 0 footprint errors ([report](pcb/Docs/DRC_report.txt)).
  The 14 warnings only say that KiCad's standard libraries were not configured on the machine
  that ran the check.
- The schematic netlist matches the PCB on all 72 pins.

### Assembly

1. Solder D1, with the band (cathode) toward the Lucid's 5V pin as printed on the silkscreen.
2. Solder C1 and C2 with **+ on the square pad**.
3. Solder the female headers for U1 (16-pin top row, 12-pin bottom row) and J10 (1x6).
4. Solder the male headers J1 to J7.
5. Plug the USB-C breakout into J10. On the **bottom side**, bridge its **VBUS** pin to the **5V**
   pad next to it and its **GND** pin to the **G** pad. Leave CC, D+ and D- open
   ([close-up](pcb/images/PickMate_v2_USB-C_bridge_closeup.png)).
6. Before plugging in the Lucid, power up and measure 5 V on J4 pin 2.
7. Plug the Lucid in **LCD facing up**, with its USB-C toward the "USB-C" mark on the left edge.

Before ordering, measure the spacing between the Lucid's two header rows with calipers. It should
be 20.32 mm (0.8 in).

### PCB parts (₹1,734)

| Qty | Ref | Part | Store code | Price (₹) |
| --- | --- | --- | --- | --- |
| 1 | U1 | Glyph S3 Lucid LCD (ESP32-S3) | GD008 | 1,499 |
| 2 | U1, J10 | Female header strip 1x40, cut to 1x16 + 1x12 + 1x6 | GEC024 | 48 |
| 1 | J1-J7 | Male header strip 1x40, cut to 3 x 1x6 + 4 x 1x3 | GEC025 | 24 |
| 2 | C1, C2 | 220 uF 50 V electrolytic | GEE022 | 58 |
| 1 | D1 | M7 rectifier diode (SMA) | GEE019 | 6 |
| 1 | J10 | USB-C breakout board, six-pin | GB007 | 99 |
| 4 | H1-H4 | M3 screw + standoff | - | - |

As a spreadsheet: [`pcb/PickMate_PCB_BOM.csv`](pcb/PickMate_PCB_BOM.csv).

### Off-board parts

| Qty | Part |
| --- | --- |
| 3 | 28BYJ-48 5 V stepper motor |
| 3 | ULN2003 stepper driver board |
| 1 | Servo for the sorting box |
| 2-3 | FC-51 IR obstacle sensor (one per dropper exit; J7 takes a third) |
| 1 | 5 V 2 A USB-C power adapter |
| - | Laser-cut side plates, 3D-printed droppers, rollers and sorting box, cardboard and tape for the belt |

### Files

| Path | What it is |
| --- | --- |
| [`pcb/Gerbers/`](pcb/Gerbers/) | The Gerber files (RS-274X) and the Excellon drill file, in mm. |
| [`pcb/PickMate_Gerbers.zip`](pcb/PickMate_Gerbers.zip) | The same files zipped, to send to the fab. |
| [`pcb/KiCad/`](pcb/KiCad/) | KiCad 7+ project (`PickMate.kicad_pro`), with the custom Lucid socket and USB-C breakout footprints. |
| [`pcb/Docs/PickMate_schematic.pdf`](pcb/Docs/PickMate_schematic.pdf) | Schematic. |
| [`pcb/Docs/`](pcb/Docs/) | Top and bottom layout PDFs, pick-and-place CSV, DRC report, schematic preview. |
| [`pcb/images/`](pcb/images/) | Renders of the board and the Gerber view. |
