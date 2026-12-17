// The real hardware behind pm_hal_t: two 28BYJ-48 steppers on ULN2003 boards, an MG90S servo,
// IR sensor modules, a buzzer and the on-board RGB light. Pins are in pins.h.
#include "app.h"
#include "pins.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/rmt_tx.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

// ---------------------------------------------------------------- steppers
// Half-stepping: eight coil patterns per cycle, 4096 of them per turn of the output shaft.
static const uint8_t HALF_STEP[8] = { 0x1, 0x3, 0x2, 0x6, 0x4, 0xC, 0x8, 0x9 };
#define RELEASE_AFTER_US 60000          // keep the coils on this long after a move so the rotor settles

typedef struct {
    gpio_num_t         pin[4];
    esp_timer_handle_t timer;
    volatile int32_t   left;            // steps still to take
    int                dir;
    uint8_t            phase;
    uint32_t           period_us, idle_us;
} axis_t;

static axis_t AX[2] = {
    [PM_AXIS_DRUM]  = { .pin = { PIN_DRUM_IN1, PIN_DRUM_IN2, PIN_DRUM_IN3, PIN_DRUM_IN4 } },
    [PM_AXIS_STRIP] = { .pin = { PIN_STRIP_IN1, PIN_STRIP_IN2, PIN_STRIP_IN3, PIN_STRIP_IN4 } },
};
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static void coils(const axis_t *a, uint8_t bits) {
    for (int i = 0; i < 4; i++) gpio_set_level(a->pin[i], (bits >> i) & 1);
}

static void step_cb(void *arg) {        // runs once per step, from the esp_timer task
    axis_t *a = arg;
    if (a->left > 0) {
        a->phase = (uint8_t)((a->phase + (a->dir > 0 ? 1 : 7)) & 7);
        coils(a, HALF_STEP[a->phase]);
        portENTER_CRITICAL(&lock);
        a->left--;
        portEXIT_CRITICAL(&lock);
        a->idle_us = 0;
        return;
    }
    a->idle_us += a->period_us;
    if (a->idle_us < RELEASE_AFTER_US) return;
    if (!pm_config()->hold) coils(a, 0);            // the gearbox holds the position; this keeps the motor and driver cool
    esp_timer_stop(a->timer);
}

static void h_move(int axis, int32_t steps, uint32_t step_us) {
    axis_t *a = &AX[axis];
    if (steps == 0) return;
    esp_timer_stop(a->timer);                       // fine if it was not running
    if (step_us < 600) step_us = 600;
    a->dir = steps > 0 ? 1 : -1;
    a->period_us = step_us; a->idle_us = 0;
    coils(a, HALF_STEP[a->phase]);                  // re-energise where we left off
    portENTER_CRITICAL(&lock);
    a->left = steps > 0 ? steps : -steps;
    portEXIT_CRITICAL(&lock);
    esp_timer_start_periodic(a->timer, step_us);
}
static bool h_busy(int axis) { return AX[axis].left > 0; }

// ---------------------------------------------------------------- servo
#define SERVO_BITS 14
static void h_servo(int deg) {
    const pm_config_t *c = pm_config();
    if (deg < 0) deg = 0;
    if (deg > 180) deg = 180;
    uint32_t us = (uint32_t)(c->servoMinUs + (c->servoMaxUs - c->servoMinUs) * deg / 180);
    uint32_t duty = (uint32_t)((uint64_t)us * (1u << SERVO_BITS) / 20000);   // 20 ms frame at 50 Hz
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

// ---------------------------------------------------------------- IR sensors
typedef struct { gpio_num_t pin; volatile uint32_t count; int64_t last_us; bool fitted; } ir_t;
static ir_t IR[3] = { [PM_IR_DROP] = { .pin = PIN_IR_DROP }, [PM_IR_1] = { .pin = PIN_IR1 }, [PM_IR_2] = { .pin = PIN_IR2 } };
static volatile int ir_active_level;    // 0 when the module pulls its output low on seeing a screw

static void ir_isr(void *arg) {
    ir_t *s = arg;
    if (gpio_get_level(s->pin) != ir_active_level) return;
    int64_t now = esp_timer_get_time();
    if (now - s->last_us < IR_LOCKOUT_MS * 1000LL) return;
    s->last_us = now;
    s->count++;
}
static void ir_setup(ir_t *s) {
    if (s->fitted) return;
    gpio_config_t io = { .pin_bit_mask = 1ULL << s->pin, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE, .intr_type = GPIO_INTR_ANYEDGE };
    gpio_config(&io);
    gpio_isr_handler_add(s->pin, ir_isr, s);
    s->fitted = true;
}
static uint32_t h_ir_take(int ch) {
    portENTER_CRITICAL(&lock);
    uint32_t n = IR[ch].count;
    IR[ch].count = 0;
    portEXIT_CRITICAL(&lock);
    return n;
}
static bool h_ir_level(int ch) { return IR[ch].fitted && gpio_get_level(IR[ch].pin) == ir_active_level; }

// ---------------------------------------------------------------- status light
// One WS2812 ("NeoPixel") LED. It takes its colour as 24 bits on a single wire, sent here by the RMT peripheral.
static rmt_channel_handle_t rgb_chan;
static rmt_encoder_handle_t rgb_enc;
static uint8_t  rgb_bytes[3];           // green, red, blue: the order the LED expects
static uint32_t rgb_shown = 0xFFFFFFFF;
static bool     led_on;

static void rgb_init(void) {
    const rmt_tx_channel_config_t ch = { .gpio_num = PIN_RGB, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 10000000, .mem_block_symbols = 64, .trans_queue_depth = 4 };
    // times in units of 0.1 us: a "0" is 0.3 us high then 0.9 us low, a "1" is 0.9 us high then 0.3 us low
    const rmt_bytes_encoder_config_t enc = {
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags.msb_first = 1,
    };
    if (rmt_new_tx_channel(&ch, &rgb_chan) != ESP_OK || rmt_new_bytes_encoder(&enc, &rgb_enc) != ESP_OK || rmt_enable(rgb_chan) != ESP_OK) rgb_chan = NULL;
}
static void rgb_show(uint8_t r, uint8_t g, uint8_t b) {
    uint32_t want = (uint32_t)r << 16 | (uint32_t)g << 8 | b;
    if (!rgb_chan || want == rgb_shown) return;
    rgb_shown = want;
    rgb_bytes[0] = (uint8_t)(g * RGB_BRIGHT / 255); rgb_bytes[1] = (uint8_t)(r * RGB_BRIGHT / 255); rgb_bytes[2] = (uint8_t)(b * RGB_BRIGHT / 255);
    const rmt_transmit_config_t tx = { .loop_count = 0, .flags.queue_nonblocking = 1 };
    rmt_transmit(rgb_chan, rgb_enc, rgb_bytes, sizeof rgb_bytes, &tx);
}

// Called from the machine loop after every pm_tick.
void hal_esp_sync_config(void) {
    const pm_config_t *c = pm_config();
    ir_active_level = c->irLow ? 0 : 1;
    if (c->dropSensor) ir_setup(&IR[PM_IR_DROP]);   // the third sensor's pin is left alone until it is switched on

    // The core says when the light is on (steady while picking, fast blink when stopped, a short blink when idle).
    // The colour is chosen here: red = stopped, amber = paused or waiting for a person, green = everything else.
    pm_status_t st;
    pm_status(&st);
    if (!led_on)                                                rgb_show(0, 0, 0);
    else if (st.state == PM_FAULT)                              rgb_show(255, 0, 0);
    else if (st.state == PM_PAUSED || st.wait != PM_WAIT_NONE)  rgb_show(255, 120, 0);
    else                                                        rgb_show(0, 255, 70);
}

// ---------------------------------------------------------------- buzzer, clock
static void h_buzzer(bool on) {
#if BUZZER_PASSIVE
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, on ? 512 : 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
#else
    gpio_set_level(PIN_BUZZER, on);
#endif
}
static void     h_led(bool on) { led_on = on; }
static uint32_t h_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static const pm_hal_t HAL = { h_move, h_busy, h_servo, h_ir_take, h_ir_level, h_buzzer, h_led, h_millis };

const pm_hal_t *hal_esp_init(void) {
    uint64_t outs = 0;
#if !BUZZER_PASSIVE
    outs |= (1ULL << PIN_BUZZER);
#endif
    for (int a = 0; a < 2; a++) for (int i = 0; i < 4; i++) outs |= 1ULL << AX[a].pin[i];
    gpio_config_t io = { .pin_bit_mask = outs, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);
    for (int a = 0; a < 2; a++) {
        coils(&AX[a], 0);
        const esp_timer_create_args_t args = { .callback = step_cb, .arg = &AX[a], .name = a ? "strip" : "drum" };
        esp_timer_create(&args, &AX[a].timer);
    }

    const ledc_timer_config_t servo_timer = { .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0, .duty_resolution = SERVO_BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK };
    ledc_timer_config(&servo_timer);
    const ledc_channel_config_t servo_ch = { .gpio_num = PIN_SERVO, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0 };
    ledc_channel_config(&servo_ch);
#if BUZZER_PASSIVE
    const ledc_timer_config_t buzz_timer = { .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1, .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 2700, .clk_cfg = LEDC_AUTO_CLK };
    ledc_timer_config(&buzz_timer);
    const ledc_channel_config_t buzz_ch = { .gpio_num = PIN_BUZZER, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_1, .timer_sel = LEDC_TIMER_1, .duty = 0 };
    ledc_channel_config(&buzz_ch);
#endif

    rgb_init();
    gpio_install_isr_service(0);
    ir_active_level = 0;
    ir_setup(&IR[PM_IR_1]);
    ir_setup(&IR[PM_IR_2]);
    return &HAL;
}
