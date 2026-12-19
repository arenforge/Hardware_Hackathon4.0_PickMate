// The Lucid's built-in display: 160 x 80 pixels, ST7735 controller on SPI.
// A slow background task redraws the whole picture whenever something on it changes. What is drawn is in lcd_screen.c.
#include "app.h"
#include "pins.h"
#include "lcd_screen.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#if PM_LCD
static const char *TAG = "lcd";
static spi_device_handle_t dev;

static void send(bool is_data, const uint8_t *bytes, size_t n) {
    if (!n) return;
    gpio_set_level(PIN_LCD_DC, is_data);
    spi_transaction_t t = { .length = n * 8, .tx_buffer = bytes };
    spi_device_transmit(dev, &t);
}
static void command(uint8_t cmd, const uint8_t *args, size_t n) { send(false, &cmd, 1); send(true, args, n); }

static bool panel_init(void) {
    const spi_bus_config_t bus = { .sclk_io_num = PIN_LCD_SCK, .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = -1, .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = LCD_W * LCD_H * 2 };
    const spi_device_interface_config_t cfg = { .clock_speed_hz = LCD_SPI_HZ, .mode = 0, .spics_io_num = PIN_LCD_CS, .queue_size = 1 };
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK || spi_bus_add_device(SPI2_HOST, &cfg, &dev) != ESP_OK) return false;
    const gpio_config_t io = { .pin_bit_mask = 1ULL << PIN_LCD_DC | 1ULL << PIN_LCD_RST | 1ULL << PIN_LCD_BL, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);
    gpio_set_level(PIN_LCD_BL, !LCD_BL_ON_LEVEL);

    gpio_set_level(PIN_LCD_RST, 0); vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1); vTaskDelay(pdMS_TO_TICKS(150));
    command(0x01, NULL, 0); vTaskDelay(pdMS_TO_TICKS(150));                 // software reset
    command(0x11, NULL, 0); vTaskDelay(pdMS_TO_TICKS(150));                 // wake up
    // frame rate, power and contrast: the values every ST7735 library uses
    command(0xB1, (const uint8_t[]){ 0x01, 0x2C, 0x2D }, 3);
    command(0xB2, (const uint8_t[]){ 0x01, 0x2C, 0x2D }, 3);
    command(0xB3, (const uint8_t[]){ 0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D }, 6);
    command(0xB4, (const uint8_t[]){ 0x07 }, 1);
    command(0xC0, (const uint8_t[]){ 0xA2, 0x02, 0x84 }, 3);
    command(0xC1, (const uint8_t[]){ 0xC5 }, 1);
    command(0xC2, (const uint8_t[]){ 0x0A, 0x00 }, 2);
    command(0xC3, (const uint8_t[]){ 0x8A, 0x2A }, 2);
    command(0xC4, (const uint8_t[]){ 0x8A, 0xEE }, 2);
    command(0xC5, (const uint8_t[]){ 0x0E }, 1);
    command(LCD_INVERT ? 0x21 : 0x20, NULL, 0);
    // landscape, with the long side left to right
    command(0x36, (const uint8_t[]){ (uint8_t)((LCD_FLIP ? 0xA0 : 0x60) | (LCD_BGR ? 0x08 : 0x00)) }, 1);
    command(0x3A, (const uint8_t[]){ 0x05 }, 1);                             // 16 bits per pixel
    command(0xE0, (const uint8_t[]){ 0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10 }, 16);
    command(0xE1, (const uint8_t[]){ 0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10 }, 16);
    command(0x13, NULL, 0);
    command(0x29, NULL, 0); vTaskDelay(pdMS_TO_TICKS(20));                  // display on
    return true;
}

static void show(const uint8_t *fb) {
    const uint16_t x0 = LCD_X_OFFSET, x1 = LCD_X_OFFSET + LCD_W - 1, y0 = LCD_Y_OFFSET, y1 = LCD_Y_OFFSET + LCD_H - 1;
    command(0x2A, (const uint8_t[]){ (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 }, 4);
    // Explicit row windows isolate panel auto-wrap from framebuffer geometry.
    (void)y1;
    for (unsigned row = 0; row < LCD_H; row++) {
        const uint16_t y = (uint16_t)(y0 + row);
        command(0x2B, (const uint8_t[]){ (uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(y >> 8), (uint8_t)y }, 4);
        command(0x2C, fb + row * LCD_W * 2, LCD_W * 2);
    }
}

static void lcd_task(void *arg) {
    (void)arg;
    uint8_t *fb = heap_caps_malloc(LCD_W * LCD_H * 2, MALLOC_CAP_DMA);
    if (!fb || !panel_init()) { ESP_LOGW(TAG, "display not started"); vTaskDelete(NULL); return; }
    static lcd_view_t now, shown;
    bool first = true;
    for (;;) {
        memset(&now, 0, sizeof now);            // so that two equal views are equal byte for byte
        core_lock();
        pm_status(&now.st);
        now.commissioning = false;
        const pm_hal_t *hal = hal_esp_init_view();
        for (int axis = 0; axis < 3; axis++) now.motor_busy[axis] = hal->stepper_busy(axis);
        now.exit_active[0] = hal->ir_level(PM_IR_1);
        now.exit_active[1] = hal->ir_level(PM_IR_2);
        hal_esp_exit_counts(now.exit_count);
        strlcpy(now.loaded, pm_loaded(), sizeof now.loaded);
        now.bays = (int)pm_config()->bayCount;
        const pm_hist_t *h = pm_hist_at(0);
        if (h) { now.has_last = true; now.last = *h; }
        core_unlock();
        // Retain the full status snapshot for live order rendering.
        net_where(now.ssid, sizeof now.ssid, now.ip, sizeof now.ip);
        if (first || memcmp(&now, &shown, sizeof now)) {
#if LCD_DIAGNOSTIC
            lcd_screen_diagnostic(fb);
#else
            lcd_screen_draw(fb, &now);
#endif
            show(fb);
            shown = now;
            if (first) { gpio_set_level(PIN_LCD_BL, LCD_BL_ON_LEVEL); first = false; }   // light up only once there is a picture
        }
        vTaskDelay(pdMS_TO_TICKS(150));
    }
}

void lcd_start(void) { xTaskCreate(lcd_task, "lcd", 4096, NULL, 2, NULL); }
#else
void lcd_start(void) {}
#endif
