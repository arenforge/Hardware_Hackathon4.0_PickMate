# Wiring and first run (first prototype)

> **This page describes the first prototype**: one drum, a link strip, two IR sensors in a row and
> a buzzer, wired by hand. It is kept for history. The current machine (v6) plugs into carrier
> PCB v2, with different pins: see [`hardware/README.md`](../hardware/README.md) for its wiring and
> assembly, and the first-run steps in the main [`README.md`](../README.md#put-it-on-the-board).

## Pins (Glyph S3 Lucid)

All of these are set in `firmware/main/pins.h`. Every pin in the first table is on the Lucid's
header strips.

| Part | Signal | GPIO (label on the board) |
| --- | --- | --- |
| Drum stepper (28BYJ-48 + ULN2003) | IN1, IN2, IN3, IN4 | 13, 14, 15, 16 (D13 to D16) |
| Strip stepper (28BYJ-48 + ULN2003) | IN1, IN2, IN3, IN4 | 6, 7, 8, 9 (IO6 to IO9) |
| Box servo (MG90S), only needed with more than one bay | signal | 10 (IO10) |
| IR sensor 1 | OUT | 1 (IO1) |
| IR sensor 2 | OUT | 2 (IO2) |
| Buzzer, through a transistor | base resistor | 17 (D17) |
| Third IR sensor at the drum exit (optional) | OUT | 18 (D18) |

Already on the board, nothing to wire:

| Part | GPIO |
| --- | --- |
| LCD (160 x 80, ST7735) | SCK 35, MOSI 36, CS 21, DC 12, reset 42, backlight 41 |
| RGB status light | 33 |

Do not connect anything to the header pins marked SCK/35 and MO/36: the LCD uses them. Leave
GPIO 0 (BOOT button), 43 and 44 (serial port) alone. Pins 4 and 5 (the Glink connector) and 37
are free. The three push buttons on the board are not used, because their GPIO numbers are not
in the board's documentation.

## What the board itself shows

- **LCD, idle:** the Wi-Fi name and the address to open on a phone, then the last order or the
  screw in the magazine. **Picking:** order number and a large count such as `7/20` with a
  progress bar. **Stopped:** a red banner and what to do.
  A drawing of the three screens is in [lcd-screens.png](lcd-screens.png).
- **RGB light:** green, steady while picking and one short blink every 2 seconds when idle.
  Amber while paused or waiting for a person. Fast red blink when stopped.

The LCD and the light were written from the board's documentation and have not been run on a
real Lucid yet. The documentation does not give the panel's fine details, so the usual values
for this size of panel are used. If the picture is wrong, change one line in
`firmware/main/pins.h` and flash again:

| What you see | Change |
| --- | --- |
| Screen stays dark, the web app works | `LCD_BL_ON_LEVEL` to 0 |
| Colours like a photo negative (white background) | `LCD_INVERT` to 0 |
| Amber words such as "Press Start" or "PAUSED", and the red stop banner, look blue | `LCD_BGR` to 0 |
| Picture upside down | `LCD_FLIP` to 1 |
| Picture shifted sideways, or a strip of noise at one edge | `LCD_X_OFFSET` to 0 |
| Picture shifted up or down | `LCD_Y_OFFSET` to 24 |
| RGB light blinks red while idle (it should be green) | swap the first two entries of `rgb_bytes` in `hal_esp.c` |
| Nothing useful on the screen at all | `PM_LCD` to 0 turns the display code off; everything else still works |

## Power

The 12 V adapter is not used: there is no buck converter to bring it down to 5 V, and the motors
and the servo are 5 V parts. **Never connect 12 V to anything on this machine.**

The whole machine runs from one **5 V, 2.5 A adapter** (any 5 V supply of 2 A or more works):

- Adapter with a USB-C plug: into the USB-C breakout. Breakout **VBUS** is the 5 V rail, breakout
  **GND** is ground. Adapter with a round plug or bare wires: + is the 5 V rail, - is ground.
- Before connecting anything, measure the rail with a multimeter: it must read about 5 V, with
  + and - the right way round.
- 5 V rail to both ULN2003 boards (their + pin) and to the servo's red wire.
- Solder or plug one 220 µF capacitor across 5 V and ground next to the servo, and the other next
  to the ULN2003 boards. Long leg (+) to 5 V, striped side to ground. They stop the servo's start-up
  kick from resetting the board.
- 5 V rail to the Lucid's **USB** pin. Not at the same time as a laptop cable in the Lucid's USB-C
  port: while flashing from the laptop, pull the wire off the USB pin and keep the grounds joined.
- Power the IR modules from the Lucid's **3V3** pin, so their output never goes above what the
  ESP32 accepts.
- Join every ground: breakout, ULN2003 boards, servo, IR modules, Lucid.

If a USB-C adapter gives no voltage on the breakout, the breakout lacks the two small resistors
a USB-C supply looks for; use a cable with the rectangular USB-A plug on the supply end instead.

Do not run the motors from the laptop's USB port or from the Lucid's 3V3 pin. Rough current at
5 V: about 0.2 A for a stepper while it moves, up to 0.7 A for the servo as it starts, about
0.2 A for the board with Wi-Fi.

## First run, without screws

Open the web app, go to **Machine**.

1. **Motor directions.** Under *Move by hand* press **+1 groove**. The drum should carry a
   groove from the magazine down towards the strip. Press **+1 pocket**: the top of the strip should
   move away from the drum, towards the box. If either goes the wrong way, set its direction to
   *Reversed* in the settings and save.
2. **Box.** With one box there is nothing to set: put it under the end of the strip. The servo
   can stay unplugged. With several bays (**Boxes to fill** in the settings), press each **Bay**
   button and change the bay angles until each bay sits under the end of the strip. If the
   servo buzzes at an end stop, bring that angle in a little.
3. **Line up.** Use **±16 steps** on the drum until a groove points straight down, and on the
   strip until a pocket sits centred under it.

## Sensor positions

Put one screw in the pocket under the drum. Press **+1 pocket** and count the presses.

| Setting | Value |
| --- | --- |
| IR 1 position | presses until IR 1's light comes on |
| IR 2 position | presses until IR 2's light comes on |
| End of the strip | presses until the screw falls off, minus 1 |

Being one pocket out is fine: the firmware allows for it.

Turn the small screw on each IR module until its light comes on for a screw and stays off for
an empty pocket. Most modules pull their output **low** when they see something, which is the
default. If the counts never move, switch *Sensor output on a screw* to *High*.

## First run, with screws

1. Set **Checking** to *Off, trust the drum* and run an order of 5. Watch only the mechanics:
   does one screw drop per groove, does it stay in its pocket, does it land in the box.
2. Set **Checking** to *IR 1 only*. Run 10. IR 1 should count 10 and the box should hold 10.
3. Set **Checking** to *IR 1 and IR 2*. Run 10 again. Both counts should read 10.
4. A drum that was just filled comes round empty for the first half turn. That is expected: the
   firmware waits for those and only stops after 6 more empty grooves in a row
   (*Empty grooves before stopping*).

## If something is off

| What you see | Likely cause |
| --- | --- |
| "No screws are coming out" straight away | IR 1 is not seeing screws: check its trim screw, its position setting and the output level setting. |
| IR 1 counts more than were ordered | The sensor also triggers on the strip itself. Turn its sensitivity down. |
| "Sensors disagree" on most orders | IR 2 is aimed badly or too insensitive. |
| "A motor did not finish its move" | Should not happen on real hardware; it means the step timer stopped. Restart the board. |
| Motors hum but do not turn | Speed too high for the load, or the 5 V rail is sagging. Lower the speed, check the supply. |
| With several bays, screws land between bays | Raise *Wait after the box turns*, or adjust the bay angles. |
