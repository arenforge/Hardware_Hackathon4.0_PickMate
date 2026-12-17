// Draws the LCD screens to image files on a laptop, to check the layout without the board.   make lcd-preview
#include "lcd_screen.h"
#include <stdio.h>
#include <string.h>

static void save(const char *name, const lcd_view_t *v) {
    static uint8_t fb[LCD_W * LCD_H * 2];
    lcd_screen_draw(fb, v);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", LCD_W, LCD_H);
    for (int i = 0; i < LCD_W * LCD_H; i++) {
        unsigned p = (unsigned)fb[i * 2] << 8 | fb[i * 2 + 1];
        unsigned char rgb[3] = { (unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("wrote %s\n", name);
}

int main(void) {
    lcd_view_t v;
    memset(&v, 0, sizeof v);
    strcpy(v.loaded, "M4x10"); v.bays = 1; strcpy(v.ssid, "PickMate"); strcpy(v.ip, "192.168.4.1");
    save("lcd-ready.ppm", &v);
    v.has_last = true; v.last.id = 3; v.last.qty = 20; v.last.ir1 = 20; v.last.result = PM_RES_OK; v.st.wait = PM_WAIT_CHANGEOVER;
    save("lcd-waiting.ppm", &v);
    v.st.wait = PM_WAIT_NONE; v.st.active = true; v.st.state = PM_RUNNING; v.st.orderId = 4; v.st.target = 20; v.st.ir1 = 7; v.st.bay = 0;
    save("lcd-picking.ppm", &v);
    v.st.target = 900; v.st.ir1 = 900; v.st.state = PM_PAUSED;
    save("lcd-widest.ppm", &v);
    v.st.target = 20; v.st.ir1 = 7; v.st.state = PM_FAULT; v.st.fault = PM_FAULT_EMPTY;
    save("lcd-stopped.ppm", &v);
    return 0;
}
