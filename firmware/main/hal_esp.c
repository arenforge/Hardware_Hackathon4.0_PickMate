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

typedef struct {
    gpio_num_t         pin[4];
    esp_timer_handle_t timer;
    volatile int32_t   left;            // steps still to take
    int                dir;
    uint8_t            phase;
    uint32_t           period_us, idle_us;
} axis_t;

static axis_t AX[3] = {
    [PM_AXIS_DRUM]  = { .pin = { PIN_DRUM_IN1, PIN_DRUM_IN2, PIN_DRUM_IN3, PIN_DRUM_IN4 } },
    [PM_AXIS_STRIP] = { .pin = { PIN_STRIP_IN1, PIN_STRIP_IN2, PIN_STRIP_IN3, PIN_STRIP_IN4 } },
};
// Third physical axis is available only through commissioning jogs.
static axis_t belt_axis = { .pin = { PIN_BELT_IN1, PIN_BELT_IN2, PIN_BELT_IN3, PIN_BELT_IN4 } };
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static void coils(const axis_t *a, uint8_t bits) {
    for (int i = 0; i < 4; i++) gpio_set_level(a->pin[i], (bits >> i) & 1);
}

static void step_cb(void *arg) {        // runs once per step, from the esp_timer task
    axis_t *a = arg;
    portENTER_CRITICAL(&lock);
    if (a->left > 0) {
        a->phase = (uint8_t)((a->phase + (a->dir > 0 ? 1 : 7)) & 7);
        coils(a, HALF_STEP[a->phase]);
        a->left--;
        portEXIT_CRITICAL(&lock);
        return; // keep the final phase for one step interval before releasing
    }
    if (a->left == 0) {
        coils(a, 0);
        esp_timer_stop(a->timer);
    }
    portEXIT_CRITICAL(&lock);
}

static void h_move(int axis, int32_t steps, uint32_t step_us) {
    if (axis < 0 || axis >= 3) return;
    if (axis == PM_AXIS_BELT && BELT_REVERSED) steps = -steps;
    axis_t *a = &AX[axis];
    portENTER_CRITICAL(&lock);
    if (steps == 0) {
        esp_timer_stop(a->timer);
        a->left = 0;
        coils(a, 0);
        portEXIT_CRITICAL(&lock);
        return;
    }
    esp_timer_stop(a->timer);                       // fine if it was not running
    if (step_us < 600) step_us = 600;
    a->dir = steps > 0 ? 1 : -1;
    a->period_us = step_us; a->idle_us = 0;
    coils(a, HALF_STEP[a->phase]);                  // re-energise where we left off
    a->left = steps > 0 ? steps : -steps;
    if (esp_timer_start_periodic(a->timer, step_us) != ESP_OK) {
        a->left = 0;
        coils(a, 0);
    }
    portEXIT_CRITICAL(&lock);
}
static bool h_busy(int axis) {
    if (axis < 0 || axis >= 3) return false;
    portENTER_CRITICAL(&lock);
    bool busy = AX[axis].left > 0;
    portEXIT_CRITICAL(&lock);
    return busy;
}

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
typedef struct { gpio_num_t pin; uint32_t count, total; bool armed, fitted; } ir_t;
static ir_t IR[3] = { [PM_IR_DROP] = { .pin = PIN_IR_DROP }, [PM_IR_1] = { .pin = PIN_IR1 }, [PM_IR_2] = { .pin = PIN_IR2 } };
static volatile int ir_active[3];       // per sensor header: 0 when the module pulls its output low on seeing a screw

static void ir_isr(void *arg) {
    ir_t *s = arg;
    // Every change of the output is counted, either way. The core turns two changes (there and back) into one screw,
    // so a screw that crosses the beam faster than the 5 ms machine tick is still caught.
    portENTER_CRITICAL_ISR(&lock);
    s->count++;
    s->total++;
    portEXIT_CRITICAL_ISR(&lock);
}
static void ir_setup(ir_t *s) {
    if (s->fitted) return;
    gpio_config_t io = { .pin_bit_mask = 1ULL << s->pin, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE, .intr_type = GPIO_INTR_ANYEDGE };
    if (gpio_config(&io) != ESP_OK) return;
    s->armed = gpio_get_level(s->pin) != ir_active[s - IR];
    if (gpio_isr_handler_add(s->pin, ir_isr, s) != ESP_OK) return;
    s->fitted = true;
}
static uint32_t h_ir_take(int ch) {
    portENTER_CRITICAL(&lock);
    uint32_t n = IR[ch].count;
    IR[ch].count = 0;
    portEXIT_CRITICAL(&lock);
    return n;
}
static bool h_ir_level(int ch) { return IR[ch].fitted && gpio_get_level(IR[ch].pin) == ir_active[ch]; }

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
    // Each sensor header is read with the setting of the magazine that counts with it (magazine A's for a spare one).
    int want[3] = { c->irLow ? 0 : 1, c->irLow ? 0 : 1, c->irLow ? 0 : 1 };
    int b_header = pm_sensor_of(1);
    if (b_header >= 0) want[b_header] = c->irBLow ? 0 : 1;
    portENTER_CRITICAL(&lock);
    for (int ch = 0; ch < 3; ch++)
        if (want[ch] != ir_active[ch]) { ir_active[ch] = want[ch]; IR[ch].armed = false; }
    portEXIT_CRITICAL(&lock);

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
    (void)on; // PCB v2 has no buzzer
}
static void     h_led(bool on) { led_on = on; }
static uint32_t h_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static const pm_hal_t HAL = { h_move, h_busy, h_servo, h_ir_take, h_ir_level, h_buzzer, h_led, h_millis };

const pm_hal_t *hal_esp_init_view(void) { return &HAL; }

void hal_esp_exit_counts(uint32_t out[2]) {
    portENTER_CRITICAL(&lock);
    out[0] = IR[PM_IR_1].total;
    out[1] = IR[PM_IR_2].total;
    portEXIT_CRITICAL(&lock);
}

const pm_hal_t *hal_esp_init(void) {
    AX[2] = belt_axis;
    uint64_t outs = 0;
    for (int a = 0; a < 3; a++) for (int i = 0; i < 4; i++) outs |= 1ULL << AX[a].pin[i];
    gpio_config_t io = { .pin_bit_mask = outs, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);
    for (int a = 0; a < 3; a++) {
        coils(&AX[a], 0);
        const esp_timer_create_args_t args = { .callback = step_cb, .arg = &AX[a], .name = a ? "strip" : "drum" };
        esp_timer_create(&args, &AX[a].timer);
    }

    const ledc_timer_config_t servo_timer = { .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0, .duty_resolution = SERVO_BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK };
    ledc_timer_config(&servo_timer);
    const ledc_channel_config_t servo_ch = { .gpio_num = PIN_SERVO, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0 };
    ledc_channel_config(&servo_ch);


    rgb_init();
    gpio_install_isr_service(0);
    ir_setup(&IR[PM_IR_1]);
    ir_setup(&IR[PM_IR_2]);
    ir_setup(&IR[PM_IR_DROP]);          // IR3: pulled up, so an empty header reads as clear
    return &HAL;
}
