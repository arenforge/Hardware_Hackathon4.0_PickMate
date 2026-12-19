// Draws the three LCD screens: ready (with the address to open), picking (the big count), stopped.
#include "lcd_screen.h"
#include "lcd_font.h"
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t r, g, b; } rgb_t;
static const rgb_t BLACK = { 0, 0, 0 }, WHITE = { 255, 255, 255 }, GREY = { 150, 150, 150 }, DIM = { 50, 50, 50 },
                   ACCENT = { 40, 205, 105 }, AMBER = { 255, 180, 60 }, RED = { 200, 40, 48 };
static uint8_t *FB;

static void px(int x, int y, rgb_t c) {
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
    uint16_t v = (uint16_t)(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3));
    FB[(y * LCD_W + x) * 2] = (uint8_t)(v >> 8);
    FB[(y * LCD_W + x) * 2 + 1] = (uint8_t)v;
}
static void fill(int x, int y, int w, int h, rgb_t c) {
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) px(xx, yy, c);
}
static int glyph(const lcd_font_t *f, char ch) {
    const char *p = strchr(f->chars, ch);
    return p && ch ? (int)(p - f->chars) : -1;
}
static int width(const lcd_font_t *f, const char *s) {
    int w = 0;
    for (; *s; s++) { int g = glyph(f, *s); if (g >= 0) w += f->width[g]; }
    return w;
}
// Draws s with its top-left corner at x, y and returns the x just after it. Letters that would pass `limit` are left out.
static int text_to(const lcd_font_t *f, int x, int y, const char *s, rgb_t fg, rgb_t bg, int limit) {
    for (; *s; s++) {
        int g = glyph(f, *s);
        if (g < 0) continue;
        int w = f->width[g];
        if (x + w > limit) break;
        const uint8_t *bits = f->bits + f->offset[g];
        for (int i = 0; i < w * f->height; i++) {
            int a = (bits[i / 2] >> (i % 2 ? 0 : 4)) & 15;
            if (!a) continue;
            rgb_t c = { (uint8_t)(bg.r + (fg.r - bg.r) * a / 15), (uint8_t)(bg.g + (fg.g - bg.g) * a / 15), (uint8_t)(bg.b + (fg.b - bg.b) * a / 15) };
            px(x + i % w, y + i / w, c);
        }
        x += w;
    }
    return x;
}
static int text(const lcd_font_t *f, int x, int y, const char *s, rgb_t fg, rgb_t bg) { return text_to(f, x, y, s, fg, bg, LCD_W); }
static void text_right(const lcd_font_t *f, int right, int y, const char *s, rgb_t fg, rgb_t bg) { text(f, right - width(f, s), y, s, fg, bg); }
static void text_centre(const lcd_font_t *f, int y, const char *s, rgb_t fg, rgb_t bg) { text(f, (LCD_W - width(f, s)) / 2, y, s, fg, bg); }

/** @brief Draw the fixed commissioning frame in RGB565, high byte first. */
void lcd_screen_diagnostic(uint8_t *fb) {
    const rgb_t red = { 255, 0, 0 }, green = { 0, 255, 0 };
    const rgb_t blue = { 0, 0, 255 }, yellow = { 255, 255, 0 };
    FB = fb;
    fill(0, 0, LCD_W, LCD_H, BLACK);
    fill(0, 0, LCD_W, 1, WHITE);
    fill(0, LCD_H - 1, LCD_W, 1, WHITE);
    fill(0, 0, 1, LCD_H, WHITE);
    fill(LCD_W - 1, 0, 1, LCD_H, WHITE);
    fill(1, 1, 8, 8, red);
    fill(LCD_W - 9, 1, 8, 8, green);
    fill(1, LCD_H - 9, 8, 8, blue);
    fill(LCD_W - 9, LCD_H - 9, 8, 8, yellow);
    // Unequal axis marks expose wrapping and transposed addressing in a photo.
    for (int x = 10; x < LCD_W - 10; x += 10)
        fill(x, LCD_H / 2 - 2, 1, 5, GREY);
    for (int y = 10; y < LCD_H - 10; y += 10)
        fill(LCD_W / 2 - 2, y, 5, 1, GREY);
    text_centre(&FONT_SMALL, 3, "TOP  X ->", WHITE, BLACK);
    text_centre(&FONT_SMALL, 21, "LCD TEST 1", WHITE, BLACK);
    text_centre(&FONT_SMALL, 46, "160 x 80", WHITE, BLACK);
    text_centre(&FONT_SMALL, 62, "BOTTOM  Y v", WHITE, BLACK);
}

void lcd_screen_draw(uint8_t *fb, const lcd_view_t *v) {
    static const char *RESULT[] = { "OK", "MISMATCH", "TOO MANY", "TOO FEW", "STOPPED", "UNCHECKED" };
    const pm_status_t *s = &v->st;
    char a[40];
    FB = fb;
    fill(0, 0, LCD_W, LCD_H, BLACK);

    if (v->commissioning) {
        text(&FONT_SMALL, 4, 1, "MOTOR TEST", AMBER, BLACK);
        snprintf(a, sizeof a, "A:%s B:%s Belt:%s", v->motor_busy[0] ? "ON" : "-",
                 v->motor_busy[1] ? "ON" : "-", v->motor_busy[2] ? "ON" : "-");
        text(&FONT_SMALL, 4, 20, a, WHITE, BLACK);
        snprintf(a, sizeof a, "IR A:%d  B:%d", v->exit_active[0], v->exit_active[1]);
        text(&FONT_SMALL, 4, 39, a, GREY, BLACK);
        snprintf(a, sizeof a, "A:%lu B:%lu", (unsigned long)v->exit_count[0], (unsigned long)v->exit_count[1]);
        text(&FONT_SMALL, 4, 59, a, WHITE, BLACK);
        return;
    }

    if (s->state == PM_FAULT) {
        fill(0, 0, LCD_W, 21, RED);
        text(&FONT_SMALL, 4, 2, "STOPPED", WHITE, RED);
        snprintf(a, sizeof a, "%ld of %ld", (long)s->ir1, (long)s->target);
        text_right(&FONT_SMALL, LCD_W - 4, 2, a, WHITE, RED);
        text(&FONT_SMALL, 4, 25, s->fault == PM_FAULT_EMPTY ? "No screws coming out" : "A motor did not finish", WHITE, BLACK);
        text(&FONT_SMALL, 4, 43, s->fault == PM_FAULT_EMPTY ? "Refill the magazine," : "Check wiring and 5 V,", GREY, BLACK);
        text(&FONT_SMALL, 4, 61, "then press Resume", GREY, BLACK);
        return;
    }

    if (s->active) {
        char tag[20];
        if (s->state == PM_PAUSED) snprintf(tag, sizeof tag, "PAUSED");
        else if (v->bays > 1) snprintf(tag, sizeof tag, "%c Box %d", 'A' + s->dropper, s->bay + 1);
        else snprintf(tag, sizeof tag, "Dropper %c", 'A' + s->dropper);
        text_right(&FONT_SMALL, LCD_W - 4, 1, tag, s->state == PM_PAUSED ? AMBER : ACCENT, BLACK);
        snprintf(a, sizeof a, "#%u", (unsigned)s->orderId);
        text_to(&FONT_SMALL, 4, 1, a, GREY, BLACK, LCD_W - 10 - width(&FONT_SMALL, tag));
        snprintf(a, sizeof a, "%ld/%ld", (long)s->ir1, (long)s->target);
        if (width(&FONT_BIG, a) <= LCD_W - 4) text_centre(&FONT_BIG, 26, a, WHITE, BLACK);
        else text_centre(&FONT_SMALL, 34, a, WHITE, BLACK);     // too wide for the big numbers (cannot happen while orders stop at 999)
        if (s->state == PM_FLUSHING) snprintf(a, sizeof a, "Belt: %lu s", (unsigned long)((s->belt_tail_ms + 999) / 1000));
        else if (s->recovery) snprintf(a, sizeof a, "Unjam %d/3", s->attempt);
        else snprintf(a, sizeof a, "Exit count");
        text(&FONT_SMALL, 4, 53, a, GREY, BLACK);
        fill(4, 74, LCD_W - 8, 3, DIM);
        if (s->target > 0) fill(4, 74, (int)((LCD_W - 8) * (s->ir1 > s->target ? s->target : s->ir1) / s->target), 5, ACCENT);
        return;
    }

    int x = text(&FONT_SMALL, 4, 1, "Pick", WHITE, BLACK);
    text(&FONT_SMALL, x, 1, "Mate", ACCENT, BLACK);
    const char *wait = s->wait == PM_WAIT_CHANGEOVER ? "Swap screws" : s->wait == PM_WAIT_BAYS ? (v->bays > 1 ? "Empty a bay" : "Empty box") : s->wait == PM_WAIT_STOCK ? "Low stock" : s->wait == PM_WAIT_START ? "Press Start" : NULL;
    text_right(&FONT_SMALL, LCD_W - 4, 1, wait ? wait : "Ready", wait ? AMBER : ACCENT, BLACK);
    snprintf(a, sizeof a, "Wi-Fi  %.18s", v->ssid);
    text(&FONT_SMALL, 4, 21, a, GREY, BLACK);
    snprintf(a, sizeof a, "http://%s", v->ip);
    text(&FONT_SMALL, 4, 40, a, WHITE, BLACK);
    if (v->has_last) snprintf(a, sizeof a, "#%u  %ld/%ld  %s", (unsigned)v->last.id, (long)v->last.ir1, (long)v->last.qty, RESULT[v->last.result <= PM_RES_UNVERIFIED ? v->last.result : 0]);
    else snprintf(a, sizeof a, "Loaded  %s", v->loaded[0] ? v->loaded : "nothing");
    text(&FONT_SMALL, 4, 60, a, v->has_last && v->last.result != PM_RES_OK ? AMBER : GREY, BLACK);
}
