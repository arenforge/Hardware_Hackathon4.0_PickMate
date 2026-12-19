// Where everything is wired on the Glyph S3 Lucid (PCB Cupid). Change a number here if the PCB differs.
// Keep clear of GPIO 0 (boot button), 43 and 44 (serial port), and of the pins the board uses itself:
// 12, 21, 35, 36, 41, 42 (LCD) and 33 (RGB light).
#pragma once

// Drum stepper: 28BYJ-48 on a ULN2003 board, inputs IN1..IN4
#define PIN_DRUM_IN1   13
#define PIN_DRUM_IN2   14
#define PIN_DRUM_IN3   15
#define PIN_DRUM_IN4   16

// Strip stepper: second 28BYJ-48 on its own ULN2003 board
#define PIN_STRIP_IN1  9
#define PIN_STRIP_IN2  8
#define PIN_STRIP_IN3  7
#define PIN_STRIP_IN4  6
// Belt M3, ULN2003 IN1..IN4.
#define PIN_BELT_IN1   2
#define PIN_BELT_IN2   1
#define PIN_BELT_IN3   4
#define PIN_BELT_IN4   5
#define BELT_REVERSED  1       // 1: the belt motor is mounted so that it turns the other way to carry screws toward the box

#define PIN_SERVO      10      // MG90S signal wire (the servo takes 5 V from the supply, not from the board)

// IR sensor modules. Power them from 3.3 V so their output never exceeds what the ESP32 accepts.
#define PIN_IR1        17
#define PIN_IR2        18
#define PIN_IR_DROP    37      // the third sensor header, IR3 (J7): a magazine can be set to count with it from the web page

// PCB v2 has no buzzer; no output pin is assigned.
#define BUZZER_PASSIVE 0       // 0: buzzer with its own oscillator (just needs power). 1: bare piezo, driven with a 2.7 kHz tone

// Status light: the RGB LED (NeoPixel) that is already on the board
#define PIN_RGB        33
#define RGB_BRIGHT     40      // 1..255. These LEDs are very bright; 40 is plenty indoors

// The LCD that is already on the board (160 x 80, ST7735), wired to these pins by the PCB.
#define PM_LCD          1      // 0: leave the display alone
#define PIN_LCD_SCK    35
#define PIN_LCD_MOSI   36
#define PIN_LCD_CS     21
#define PIN_LCD_DC     12
#define PIN_LCD_RST    42
#define PIN_LCD_BL     41
// The board's documentation does not give the next six values. They are the usual ones for this size of panel.
// If the picture is wrong on first power-up, docs/WIRING.md says which one to change.
#define LCD_BL_ON_LEVEL 1      // screen stays dark: try 0
#define LCD_INVERT      0      // confirmed on the Lucid: inversion produces a photo negative
#define LCD_DIAGNOSTIC  0      // geometry accepted; show live commissioning status
#define LCD_SPI_HZ      4000000 // diagnostic trial: isolate transfer integrity from panel geometry
#define LCD_BGR         1      // red and blue are swapped (the red STOPPED banner and amber words look blue): try 0
#define LCD_FLIP        0      // picture is upside down: 1
#define LCD_X_OFFSET    1      // picture is shifted sideways or has a strip of noise at an edge: try 0
#define LCD_Y_OFFSET    26     // picture is shifted up or down: try 24

// No header pin is free: PCB v2 uses every one.
// The board's three push buttons are not used: their GPIO numbers are not in the board's documentation.

// Wi-Fi network the board creates. The password must be 8 characters or more; "" makes it open.
#define PM_AP_SSID     "PickMate"
#define PM_AP_PASS     "pickmate81"
#define PM_HOSTNAME    "pickmate"   // http://pickmate.local when the mdns component is added (see README)

#define IR_LOCKOUT_MS  250     // one screw can make the sensor flicker; ignore repeats for this long
