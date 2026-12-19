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

static void portal_setup(void) {
    // a magazine counts with whichever sensor header the settings name
    fresh(); CHECK(pm_config_set("{\"sensorA\":3}") == NULL);
    CHECK(pm_sensor_of(0) == PM_IR_DROP); CHECK(pm_sensor_of(1) == PM_IR_2);
    CHECK(pm_order_add("M4x10", 3, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(45000);
    CHECK(pm_hist_count() == 1);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 3); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
    CHECK(SIM.box[0] == 3);
    CHECK(pm_config_set("{\"sensorA\":2}") != NULL);                    // magazine B already counts with IR2
    CHECK(pm_config_set("{\"sensorA\":2,\"sensorB\":1}") == NULL);      // swapping the two is fine
    CHECK(pm_sensor_of(0) == PM_IR_2); CHECK(pm_sensor_of(1) == PM_IR_1);

    // sensors that read the other way round (a wrong setting, a different module) are learned while idle:
    // nothing looks blocked, the order starts, and every screw is still counted once
    fresh(); SIM.flip = true; advance(2500);
    CHECK(!pm_eye(0)); CHECK(!pm_eye(1));
    CHECK(pm_order_add("M4x10", 5, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(400);
    CHECK(status().active); advance(45000);
    CHECK(pm_hist_count() == 1); CHECK(SIM.box[0] == 5);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 5); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }

    // during the belt run the dropper can be run and stopped by hand, outside the count
    fresh(); CHECK(pm_control("feed") != NULL); CHECK(pm_control("hold") != NULL);
    CHECK(pm_order_add("M4x10", 2, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(4000);
    CHECK(status().state == PM_FLUSHING); CHECK(pm_control("feed") == NULL); advance(1000);
    CHECK(SIM_HAL.stepper_busy(PM_AXIS_DRUM)); advance(25000);
    CHECK(status().state == PM_FLUSHING); CHECK(SIM_HAL.stepper_busy(PM_AXIS_DRUM)); CHECK(status().ir1 == 2);
    CHECK(pm_control("hold") == NULL); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM)); advance(5000);
    CHECK(status().state == PM_FLUSHING); CHECK(SIM_HAL.stepper_busy(PM_AXIS_BELT)); advance(25000);
    CHECK(status().state == PM_IDLE); CHECK(pm_hist_count() == 1);
    if (pm_hist_at(0)) CHECK(pm_hist_at(0)->ir1 == 2);
    // the dropper can be stopped by hand before the count is reached; the belt still carries what fell
    fresh(); CHECK(pm_order_add("M4x10", 50, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(4000);
    CHECK(status().state == PM_RUNNING); CHECK(pm_control("hold") == NULL);
    CHECK(status().state == PM_FLUSHING); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM)); advance(25000);
    CHECK(status().state == PM_IDLE); CHECK(pm_hist_count() == 1);
    // one exact rotation, to check the steps-per-turn setting
    fresh(); CHECK(pm_jog("m1turn", 2) != NULL); CHECK(pm_jog("m1turn", 1) == NULL);
    CHECK(SIM_HAL.stepper_busy(PM_AXIS_DRUM)); advance(5000); CHECK(SIM_HAL.stepper_busy(PM_AXIS_DRUM));
    advance(3000); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM));

    // with a single box, the next order starts without anyone saying the box was emptied
    fresh(); CHECK(pm_order_add("M4x10", 2, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(45000);
    CHECK(pm_hist_count() == 1); CHECK(pm_bay(0)->state == PM_BAY_READY);
    CHECK(pm_order_add("M4x25", 3, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(400);
    CHECK(status().active); advance(45000);
    CHECK(pm_hist_count() == 2);
    if (pm_hist_at(0)) CHECK(pm_hist_at(0)->ir1 == 3);

    // screws that cross the beam faster than the machine looks are still counted, each one once
    fresh(); SIM.quick = true;
    CHECK(pm_order_add("M4x25", 7, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(45000);
    CHECK(pm_hist_count() == 1); CHECK(SIM.box[0] == 7);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 7); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
    // the belt runs 20 seconds after the last screw, and can be told the screws are in
    fresh(); CHECK(pm_config()->transportAMs == 20000);
    CHECK(pm_control("done") != NULL);                                  // nothing is running
    CHECK(pm_order_add("M4x10", 2, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(4000);
    CHECK(status().state == PM_FLUSHING); CHECK(SIM_HAL.stepper_busy(PM_AXIS_BELT));
    advance(12000); CHECK(status().state == PM_FLUSHING);               // still carrying after 10 s
    CHECK(pm_control("done") == NULL); CHECK(status().state == PM_IDLE); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_BELT));
    CHECK(pm_hist_count() == 1);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 2); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
    // saved data from before gets the longer belt run once; a value the owner chose is left alone
    fresh(); static pm_persist_t older; pm_export(&older);
    older.cfg.cfgRev = 0; older.cfg.transportAMs = 10000; older.cfg.transportBMs = 7000;
    pm_init(&SIM_HAL, &older, true);
    CHECK(pm_config()->transportAMs == 20000); CHECK(pm_config()->transportBMs == 7000); CHECK(pm_config()->cfgRev == 3);
    CHECK(pm_config()->lastTurn == 2048);
    // ... and is switched once to counting by the turns of the droppers, so an order runs with no sensor at all
    CHECK(pm_sensor_of(0) == -1); CHECK(pm_sensor_of(1) == -1);
    SIM.quick = true; SIM.flip = true;                                  // whatever the sensors do is ignored
    CHECK(pm_order_add("M4x25", 4, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(45000);
    CHECK(pm_hist_count() == 1); CHECK(status().state == PM_IDLE);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 4); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
    static pm_persist_t again; pm_export(&again); again.cfg.sensorA = 1;   // the owner switches a sensor back on
    pm_init(&SIM_HAL, &again, true); CHECK(pm_sensor_of(0) == PM_IR_1);    // and it stays on: the switch happens once

    // a magazine set to run without a sensor counts by the turns of its dropper and stops on the number asked for
    fresh(); CHECK(pm_config_set("{\"sensorA\":4}") == NULL); CHECK(pm_sensor_of(0) == -1);
    CHECK(pm_order_add("M4x10", 6, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL);
    advance(3000); CHECK(status().state == PM_RUNNING); CHECK(status().ir1 >= 1 && status().ir1 <= 4);   // about one a second at 6 a turn, 10 rpm
    for (int i = 0; i < 4000 && status().state != PM_FLUSHING; i++) advance(5);
    CHECK(status().state == PM_FLUSHING); CHECK(status().ir1 == 6);
    CHECK(SIM_HAL.stepper_busy(PM_AXIS_DRUM));                           // it finishes one more pocket so the last screw drops
    advance(5000); CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM));           // and then stops by itself
    advance(45000); CHECK(pm_hist_count() == 1); CHECK(status().state == PM_IDLE);
    if (pm_hist_at(0)) { CHECK(pm_hist_at(0)->ir1 == 6); CHECK(pm_hist_at(0)->result == PM_RES_UNVERIFIED); }
    CHECK(!SIM_HAL.stepper_busy(PM_AXIS_DRUM)); CHECK(pm_sku_find("M4x10")->stock == 94);
    CHECK(pm_config_set("{\"sensorA\":4,\"sensorB\":4}") == NULL);  // both may run without one
    // with no screws and no sensor there is nothing to notice: it still stops on the number, never runs on
    fresh(); SIM.magazine_b = 0; CHECK(pm_config_set("{\"sensorB\":4,\"teeth\":8}") == NULL);
    CHECK(pm_order_add("M4x25", 4, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(45000);
    CHECK(status().state == PM_IDLE); CHECK(pm_hist_count() == 1);
    if (pm_hist_at(0)) CHECK(pm_hist_at(0)->ir1 == 4);

    // a new screw type is added, put in a magazine, picked, and removed again, with no rebuild
    fresh(); CHECK(pm_sku_upsert("M5x12", "M5 x 12 mm", 30, true, 5, true) == NULL);
    CHECK(pm_order_add("M5x12", 2, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(500);
    CHECK(status().wait == PM_WAIT_CHANGEOVER);                         // no magazine holds it yet
    CHECK(pm_config_set("{\"magazineB\":3}") == NULL); advance(45000);
    CHECK(pm_hist_count() == 1); CHECK(status().dropper == 1);
    if (pm_hist_at(0)) CHECK(pm_hist_at(0)->ir1 == 2);
    CHECK(pm_sku_find("M5x12")->stock == 28);
    CHECK(pm_sku_delete("M5x12") != NULL);                               // still in magazine B
    CHECK(pm_config_set("{\"magazineB\":0}") == NULL);                 // magazine B switched off
    CHECK(pm_sku_delete("M5x12") == NULL);
    CHECK(pm_bay_clear(-1) == NULL);
    CHECK(pm_order_add("M4x25", 1, -1, "", NULL) == NULL); CHECK(pm_control("start") == NULL); advance(500);
    CHECK(status().wait == PM_WAIT_CHANGEOVER); CHECK(!status().active);

    // the screw list tells the page which slot each screw is in, and what each magazine's sensor sees
    char mem[8192]; pm_buf_t out; const char *type;
    pm_buf_init(&out, mem, sizeof mem);
    CHECK(pm_api("GET", "/api/state", "", "", &out, &type) == 200);
    CHECK(strstr(mem, "\"slot\":0") != NULL); CHECK(strstr(mem, "\"eye\":[") != NULL);

    // saved data from the first v6 firmware gets the real screw names once, and keeps its stock
    fresh(); static pm_persist_t was; pm_export(&was);
    snprintf(was.skus[0].id, sizeof was.skus[0].id, "M4x16"); snprintf(was.skus[0].name, sizeof was.skus[0].name, "M4 x 16 mm");
    snprintf(was.skus[1].id, sizeof was.skus[1].id, "M4x12"); snprintf(was.skus[1].name, sizeof was.skus[1].name, "M4 x 12 mm");
    pm_init(&SIM_HAL, &was, true);
    CHECK(pm_sku_find("M4x16") == NULL); CHECK(pm_sku_find("M4x12") == NULL);
    CHECK(pm_sku_find("M4x10") != NULL); CHECK(pm_sku_find("M4x25") != NULL);
    if (pm_sku_find("M4x10")) CHECK(pm_sku_find("M4x10")->stock == 100);
    if (pm_sku_find("M4x25")) CHECK(strcmp(pm_sku_find("M4x25")->name, "M4 x 25 mm") == 0);
}

int main(void) {
    stuck_screws(); motor_test(); saved_data(); portal_setup();
    for (int source = 0; source < 2; source++) {
        const int quantities[] = { 1, 2, 10 };
        for (unsigned i = 0; i < sizeof quantities / sizeof quantities[0]; i++)
            batch(source == 0 ? "M4x10" : "M4x25", source, quantities[i]);
    }
    fresh(); SIM.tray = 0;
    CHECK(pm_order_add("M4x10", 2, -1, "empty", NULL) == NULL);
    CHECK(pm_control("start") == NULL); advance(45000);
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
