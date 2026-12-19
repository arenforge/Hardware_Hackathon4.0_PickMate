// V6 regressions: compare exit counts with independent simulated material.
#include "pm_core.h"
#include "sim_hal.h"
#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static pm_status_t status(void) { pm_status_t value; pm_status(&value); return value; }
static void advance(uint32_t ms) {
    for (uint32_t elapsed = 0; elapsed < ms; elapsed += 5) { sim_advance(5); pm_tick(); }
}
static void fresh(void) {
    sim_reset(42); pm_init(&SIM_HAL, NULL, true);
    CHECK(pm_stock("M4x10", 100, false, "fixture") == NULL);
    CHECK(pm_stock("M4x25", 100, false, "fixture") == NULL);
}
static void batch(const char *sku, int source, int quantity) {
    fresh();
    CHECK(pm_order_add(sku, quantity, -1, "batch", NULL) == NULL);
    advance(1000); CHECK(!status().active); // explicit Start, never queue autostart
    CHECK(pm_control("start") == NULL);
    advance(100); CHECK(status().dropper == source);
    advance(60000);
    CHECK(status().state == PM_IDLE);
    CHECK(pm_hist_count() == 1);
    const pm_hist_t *history = pm_hist_at(0);
    CHECK(history != NULL);
    if (history) { CHECK(history->ir1 == quantity); CHECK(history->result == PM_RES_UNVERIFIED); }
    CHECK(SIM.box[0] == quantity);
    CHECK(SIM.in_transit == 0);
    CHECK(pm_sku_find(sku)->stock == 100 - quantity);
    CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM));
    CHECK(!SIM_HAL.stepper_busy(PM_AXIS_STRIP));
    CHECK(!SIM_HAL.stepper_busy(PM_AXIS_BELT));
}
// How long an order with an empty magazine takes to give up, for a given number of shakes per try.
static uint32_t time_to_fault(int shakes) {
    fresh(); SIM.tray = 0;
    char body[40]; snprintf(body, sizeof body, "{\"jamShakes\":%d}", shakes);
    CHECK(pm_config_set(body) == NULL);
    CHECK(pm_order_add("M4x10", 2, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL);
    uint32_t t0 = sim_now();
    for (int i = 0; i < 12000 && status().state != PM_FAULT; i++) advance(5);
    CHECK(status().state == PM_FAULT); CHECK(status().attempt == 3);
    uint32_t took = sim_now() - t0;
    CHECK(pm_control("abort") == NULL);
    return took;
}
static void stuck_screws(void) {
    // each try shakes back and forward as many times as the setting says
    uint32_t one = time_to_fault(1), four = time_to_fault(4);
    CHECK(four > one + 4000 && four < one + 6500);        // 3 tries x 3 more shakes of about 0.58 s
    // a screw that comes free clears the try counter, so a later stall starts from try 1 again
    fresh(); SIM.tray = 0;
    CHECK(pm_order_add("M4x10", 5, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL);
    advance(4500); CHECK(status().attempt == 1); CHECK(status().ir1 == 0);
    SIM.tray = 50; advance(8000);
    CHECK(status().state != PM_FAULT); CHECK(status().attempt == 0);
    advance(20000); CHECK(pm_hist_count() == 1);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 5); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
}
static void motor_test(void) {
    fresh();
    CHECK(pm_jog("m3run", 1) == NULL); advance(3000);
    CHECK(SIM_HAL.stepper_busy(PM_AXIS_BELT)); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM));     // still turning, and only that motor
    CHECK(pm_order_add("M4x10", 1, -1, "", NULL) == NULL); CHECK(pm_control("start") != NULL); // no order during a test
    CHECK(pm_jog("m3run", -1) == NULL); advance(500); CHECK(SIM_HAL.stepper_busy(PM_AXIS_BELT));
    CHECK(pm_jog("m3run", 0) == NULL); advance(20); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_BELT));
    CHECK(pm_jog("m1run", 2) != NULL); CHECK(pm_jog("m4run", 1) != NULL);
    CHECK(pm_jog("m2run", 1) == NULL); advance(200); CHECK(SIM_HAL.stepper_busy(PM_AXIS_STRIP));
    CHECK(pm_control("stop") == NULL); advance(20); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_STRIP)); // Stop ends a test too
    CHECK(pm_jog("m1run", 1) == NULL); advance(121000); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM)); // a forgotten test stops by itself
}
static void saved_data(void) {
    fresh(); CHECK(pm_config_set("{\"beltRpm10\":150,\"transportAMs\":7000}") == NULL);
    static pm_persist_t keep; pm_export(&keep);
    pm_init(&SIM_HAL, &keep, true);                       // a normal restart: everything is back
    CHECK(pm_config()->beltRpm10 == 150); CHECK(pm_config()->transportAMs == 7000); CHECK(pm_sku_find("M4x10")->stock == 100);
    keep.cfg.jamShakes = 0; keep.cfg.jamRpm10 = 99999;    // two values out of range, as an older or damaged save could hold
    pm_init(&SIM_HAL, &keep, true);
    CHECK(pm_config()->jamShakes == 2); CHECK(pm_config()->jamRpm10 == 50);       // only those two go back to default
    CHECK(pm_config()->beltRpm10 == 150); CHECK(pm_sku_find("M4x10")->stock == 100); // the rest is kept
}

int main(void) {
    stuck_screws(); motor_test(); saved_data();
    for (int source = 0; source < 2; source++) {
        const int quantities[] = { 1, 2, 10 };
        for (unsigned i = 0; i < sizeof quantities / sizeof quantities[0]; i++)
            batch(source == 0 ? "M4x10" : "M4x25", source, quantities[i]);
    }
    fresh(); SIM.tray = 0;
    CHECK(pm_order_add("M4x10", 2, -1, "empty", NULL) == NULL);
    CHECK(pm_control("start") == NULL); advance(30000);
    CHECK(status().state == PM_FAULT); CHECK(status().fault == PM_FAULT_EMPTY);
    CHECK(!SIM_HAL.stepper_busy(0)); CHECK(pm_control("resume") != NULL);
    CHECK(pm_control("abort") == NULL); CHECK(!status().active);
    fresh(); CHECK(pm_order_add("M4x25", 10, -1, "pause", NULL) == NULL);
    CHECK(pm_control("start") == NULL); advance(1000);
    CHECK(pm_control("pause") == NULL); CHECK(status().state == PM_PAUSED);
    CHECK(pm_jog("m1", 256) != NULL); CHECK(pm_config_set("{\"beltDir\":-1}") != NULL);
    CHECK(pm_control("abort") == NULL); CHECK(!status().active);
    for (int axis = 0; axis < 3; axis++) CHECK(!SIM_HAL.stepper_busy(axis));
    fresh(); CHECK(pm_config_set("{\"beltDir\":0}") != NULL);
    CHECK(pm_jog("m1", 0) != NULL); CHECK(pm_jog("m3", 513) != NULL);
    CHECK(pm_order_add("M4x10", 0, -1, "", NULL) != NULL);
    CHECK(pm_order_add("M4x10", 1000, -1, "", NULL) != NULL);
    CHECK(pm_order_add("unknown", 1, -1, "", NULL) != NULL);
    CHECK(pm_config_set("{\"transportAMs\":100}") == NULL);
    CHECK(pm_order_add("M4x10", 1, -1, "short transport", NULL) == NULL);
    CHECK(pm_control("start") == NULL); advance(10000);
    CHECK(SIM.box[0] == 0); CHECK(SIM.in_transit == 1); // timer is not arrival verification
    static pm_persist_t saved; pm_export(&saved);
    pm_init(&SIM_HAL, &saved, true); CHECK(pm_hist_count() == 1);
    CHECK(pm_config()->transportAMs == 100); CHECK(!status().active);
    char mem[8192]; pm_buf_t out; const char *type;
    pm_buf_init(&out, mem, sizeof mem);
    CHECK(pm_api("GET", "/api/state", "", "", &out, &type) == 200);
    CHECK(strstr(mem, "\"dropper\"") != NULL);
    CHECK(pm_api("POST", "/api/order", "", "{}", &out, &type) == 400);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
