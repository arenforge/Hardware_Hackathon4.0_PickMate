// What the on-board LCD shows. Plain C with no ESP32 calls, so the layout can be previewed on a laptop
// (firmware/sim: make lcd-preview). lcd.c fills in the view and sends the picture to the display.
#pragma once
#include "pm_core.h"

#define LCD_W 160
#define LCD_H 80

typedef struct {
    pm_status_t st;
    bool commissioning;
    bool motor_busy[3];
    bool exit_active[2];
    uint32_t exit_count[2];
    char        loaded[PM_ID_LEN];      // screw in the magazine
    int         bays;                   // how many bays are switched on (1: a single box)
    char        ssid[33], ip[20];       // how to reach the web app
    bool        has_last;
    pm_hist_t   last;                   // newest finished order
} lcd_view_t;

// fb: LCD_W * LCD_H pixels, 2 bytes each (RGB565, high byte first), top-left pixel first.
void lcd_screen_draw(uint8_t *fb, const lcd_view_t *v);

/** @brief Draw calibration geometry into an LCD_W * LCD_H * 2 byte buffer.
 * @param fb Writable RGB565 framebuffer, high byte first.
 */
void lcd_screen_diagnostic(uint8_t *fb);
