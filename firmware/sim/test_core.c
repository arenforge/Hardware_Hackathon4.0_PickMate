// Tests for the PickMate core. Each one runs a pretend machine in virtual time and checks
// what really fell into the bays against what the firmware believes.   make test
#include "pm_core.h"
#include "sim_hal.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("    FAILED line %d: %s\n", __LINE__, #cond); } } while (0)
#define EQ(a, b) do { checks++; long _a = (long)(a), _b = (long)(b); if (_a != _b) { failures++; printf("    FAILED line %d: %s is %ld, expected %ld\n", __LINE__, #a, _a, _b); } } while (0)

static pm_status_t st(void) { pm_status_t s; pm_status(&s); return s; }
static void step(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 5) { sim_advance(5); pm_tick(); } }
static bool busy(void) { pm_status_t s = st(); return s.active || (s.queueLen > 0 && s.wait == PM_WAIT_NONE); }
// Runs until the machine has nothing left to do, or stops for a person (pause, fault, waiting).
static bool settle(uint32_t max_ms) {
    for (uint32_t t = 0; t < max_ms; t += 5) {
        sim_advance(5); pm_tick();
        pm_status_t s = st();
        if (s.state == PM_FAULT || s.state == PM_PAUSED) return true;
        if (!busy() && t > 50) return true;
    }
    return false;
}
// Most tests run a larger machine than the factory default: four bays and three screw types with plenty of stock.
static void fresh(unsigned seed, bool primed) {
    sim_reset(seed);
    if (primed) sim_prime();
    pm_init(&SIM_HAL, NULL, true);
    pm_config_set("{\"bayCount\":4}");
    pm_sku_upsert("M4x10-SHCS", "M4 x 10 Socket Head", 150, true, 40, true);
    pm_sku_upsert("M4x6-SHCS", "M4 x 6 Socket Head", 150, true, 40, true);
    pm_sku_upsert("M4x10-PAN", "M4 x 10 Pan Head", 30, true, 10, true);
    pm_load("M4x10-SHCS");
}
static void set(const char *json) { const char *e = pm_config_set(json); if (e) { failures++; printf("    config refused: %s\n", e); } }
// Newest finished order. Never NULL, so one failed check does not crash the rest.
static const pm_hist_t *last(void) {
    static const pm_hist_t none = { .result = 99 };
    const pm_hist_t *h = pm_hist_at(0);
    if (!h) { pm_status_t s = st(); printf("    no finished order: state %d fault %d wait %d ir1 %ld miss %ld\n", s.state, s.fault, s.wait, (long)s.ir1, (long)s.miss); }
    return h ? h : &none;
}
static int box_total(void) { return SIM.box[0] + SIM.box[1] + SIM.box[2] + SIM.box[3]; }

static void t_one_box_default(void) {
    sim_reset(7); sim_prime(); SIM.tray = 20;
    pm_init(&SIM_HAL, NULL, true);                      // factory settings, no test fixture
    EQ(pm_config()->bayCount, 1);
    CHECK(pm_sku_find("M4x10") && pm_sku_find("M4x25") && strcmp(pm_loaded(), "M4x10") == 0);
    EQ(pm_sku_find("M4x10")->stock, 20); EQ(pm_sku_find("M4x25")->stock, 15);
    CHECK(pm_order_add("M4x10", 5, 1, "", NULL) != NULL);     // there is no bay 2
    CHECK(pm_order_add("M4x10", 5, -1, "", NULL) == NULL);
    CHECK(pm_order_add("M4x10", 4, 0, "", NULL) == NULL);
    CHECK(settle(120000));
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 5);
    EQ(st().wait, PM_WAIT_BAYS);                        // the second order waits for the box to be emptied
    EQ(st().queueLen, 1);
    CHECK(pm_bay_clear(-1) == NULL); SIM.box[0] = 0;
    CHECK(settle(120000));
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 4); EQ(SIM.box[1] + SIM.box[2] + SIM.box[3] + SIM.lost, 0);
    EQ(pm_sku_find("M4x10")->stock, 11);
    CHECK(pm_bay_clear(-1) == NULL);
    CHECK(pm_order_add("M4x25", 3, -1, "", NULL) == NULL);     // the other length: same magazine, a changeover prompt
    CHECK(settle(5000));
    EQ(st().wait, PM_WAIT_CHANGEOVER);
    CHECK(pm_load("M4x25") == NULL); SIM.tray = 15;
    CHECK(settle(120000));
    EQ(last()->result, PM_RES_OK); EQ(pm_sku_find("M4x25")->stock, 12);
    // switching bays back on and off again
    CHECK(pm_bay_clear(-1) == NULL);
    CHECK(pm_config_set("{\"bayCount\":3}") == NULL);
    CHECK(pm_order_add("M4x25", 2, 2, "", NULL) == NULL);
    CHECK(pm_order_add("M4x25", 2, 3, "", NULL) != NULL);
    CHECK(settle(120000));
    EQ(pm_bay(2)->state, PM_BAY_READY);
    CHECK(pm_config_set("{\"bayCount\":1}") == NULL);
    EQ(pm_bay(2)->state, PM_BAY_FREE);
}

static void t_basic(void) {
    fresh(1, true);
    CHECK(pm_order_add("M4x10-SHCS", 10, -1, "bench", NULL) == NULL);
    CHECK(settle(120000));
    const pm_hist_t *h = last();
    EQ(h->result, PM_RES_OK); EQ(h->ir1, 10); EQ(h->ir2, 10); EQ(h->miss, 0);
    EQ(SIM.box[0], 10); EQ(SIM.lost, 0);
    EQ(pm_sku_find("M4x10-SHCS")->stock, 140);
    EQ(pm_sku_find("M4x10-SHCS")->picked, 10);
    EQ(SIM.beeps, 1);                                   // one short beep for a good order
}

static void t_unprimed(void) {                          // empty drum: the first three grooves come round empty
    fresh(2, false);
    pm_order_add("M4x10-SHCS", 5, -1, "", NULL);
    CHECK(settle(200000));
    EQ(st().state, PM_IDLE);
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 5); EQ(last()->miss, 3);
}

static void t_misses(void) {                            // one groove in five comes round empty: still exactly 40
    for (unsigned seed = 3; seed < 23; seed++) {
        fresh(seed, true);
        SIM.missRate = 0.2;
        pm_order_add("M4x10-SHCS", 40, 2, "", NULL);
        CHECK(settle(900000));
        if (st().state == PM_FAULT) { pm_control("resume"); CHECK(settle(900000)); }
        EQ(last()->result, PM_RES_OK); EQ(SIM.box[2], 40); EQ(box_total(), 40);
    }
}

static void t_fast_and_drop_sensor(void) {
    fresh(30, true);
    set("{\"fast\":1}");
    SIM.missRate = 0.15;
    pm_order_add("M4x10-SHCS", 25, -1, "", NULL);
    CHECK(settle(600000));
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 25);

    for (unsigned seed = 31; seed < 41; seed++) {       // sensor at the drum exit, drum starts empty
        fresh(seed, false);
        set("{\"dropSensor\":1}");
        SIM.missRate = 0.25;
        pm_order_add("M4x10-SHCS", 25, -1, "", NULL);
        CHECK(settle(600000));
        while (st().state == PM_FAULT) { pm_control("resume"); CHECK(settle(600000)); }
        EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 25);
        CHECK(last()->miss >= 3);
    }
}

static void t_sensor_offset(void) {                     // sensors mounted one pocket early or late: the count must not change
    for (int off = -1; off <= 1; off++) for (unsigned seed = 40; seed < 52; seed++) {
        fresh(seed, seed % 2 == 0);
        SIM.d1 += off; SIM.d2 += off;
        SIM.missRate = 0.2;
        pm_order_add("M4x10-SHCS", 30, -1, "", NULL);
        CHECK(settle(900000));
        while (st().state == PM_FAULT) { pm_control("resume"); CHECK(settle(900000)); }
        EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 30); EQ(last()->ir2, 30);
    }
}

static void t_mismatch(void) {                          // IR 2 goes blind for a moment: the order must be flagged, loudly
    fresh(50, true);
    SIM.ir2Blind = 0.3;
    pm_order_add("M4x10-SHCS", 20, -1, "", NULL);
    CHECK(settle(600000));
    EQ(last()->result, PM_RES_MISMATCH);
    EQ(last()->ir1, 20); CHECK(last()->ir2 < 20);
    EQ(SIM.box[0], 20);
    step(5000);                                         // let the buzzer finish
    EQ(SIM.beeps, 3);
}

static void t_empty_tray(void) {
    fresh(60, true);
    SIM.tray = 4;                                       // plus the 3 already in the grooves
    pm_order_add("M4x10-SHCS", 15, -1, "", NULL);
    CHECK(settle(900000));
    EQ(st().state, PM_FAULT); EQ(st().fault, PM_FAULT_EMPTY);
    CHECK(SIM.buzzer || SIM.beeps > 0);
    CHECK(pm_config_set("{\"fast\":1}") != NULL);       // no settings changes mid-order
    SIM.tray = 100;
    CHECK(pm_control("resume") == NULL);
    CHECK(settle(900000));
    EQ(st().state, PM_IDLE);
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 15);
}

static void t_pause_abort(void) {
    fresh(70, true);
    pm_order_add("M4x10-SHCS", 30, -1, "", NULL);
    step(15000);
    CHECK(pm_control("pause") == NULL);
    CHECK(settle(20000));
    EQ(st().state, PM_PAUSED);
    int before = st().ir1;
    step(10000);
    EQ(st().ir1, before);                               // nothing moves while paused
    CHECK(pm_jog("strip", 1) != NULL);                  // and the strip cannot be jogged mid-order
    CHECK(pm_control("resume") == NULL);
    step(20000);
    CHECK(st().ir1 > before || st().dropped > 0);
    CHECK(pm_control("abort") == NULL);
    CHECK(settle(200000));
    EQ(st().state, PM_IDLE);
    const pm_hist_t *h = last();
    EQ(h->result, PM_RES_ABORTED);
    CHECK(h->ir1 < 30);
    EQ(SIM.box[0], h->ir1);                             // everything that was dropped was carried out and counted
    for (int i = 0; i < 64; i++) CHECK(!SIM.pocket[i]);
}

static void t_queue_bays_changeover(void) {
    fresh(80, true);
    for (int i = 0; i < 5; i++) CHECK(pm_order_add("M4x10-SHCS", 3, -1, "", NULL) == NULL);
    CHECK(pm_order_add("M4x6-SHCS", 2, -1, "", NULL) == NULL);
    CHECK(settle(900000));
    EQ(st().wait, PM_WAIT_BAYS); EQ(st().queueLen, 2);
    for (int i = 0; i < 4; i++) EQ(SIM.box[i], 3);
    CHECK(pm_bay_clear(1) == NULL);
    CHECK(settle(900000));
    EQ(SIM.box[1], 6);
    EQ(st().wait, PM_WAIT_CHANGEOVER);                  // the next order is for a different screw
    CHECK(pm_load("M4x6-SHCS") == NULL);
    step(500);
    EQ(st().wait, PM_WAIT_BAYS);                        // right screw now, but every bay is still full
    CHECK(pm_bay_clear(-1) == NULL);
    CHECK(settle(900000));
    EQ(st().queueLen, 0); EQ(pm_hist_count(), 6);
    EQ(last()->result, PM_RES_OK);
    EQ(pm_sku_find("M4x6-SHCS")->stock, 148);
    EQ(pm_sku_find("M4x10-SHCS")->stock, 135);
}

static void t_manual_start_and_stock(void) {
    fresh(90, true);
    set("{\"autostart\":0}");
    pm_order_add("M4x10-PAN", 40, -1, "", NULL);        // only 30 in stock
    CHECK(pm_load("M4x10-PAN") == NULL);
    step(1000);
    EQ(st().wait, PM_WAIT_START); CHECK(!st().active);
    CHECK(pm_control("start") == NULL);
    step(1000);
    EQ(st().wait, PM_WAIT_STOCK);
    CHECK(pm_stock("M4x10-PAN", 50, true, "Refill") == NULL);
    CHECK(settle(900000));
    EQ(last()->result, PM_RES_OK); EQ(SIM.box[0], 40);
    EQ(pm_sku_find("M4x10-PAN")->stock, 40);
}

static void t_open_loop(void) {                         // no sensors fitted yet: trust the drum, and say so in the record
    fresh(100, true);
    set("{\"verify\":0}");
    pm_order_add("M4x10-SHCS", 12, 3, "", NULL);
    CHECK(settle(300000));
    EQ(last()->result, PM_RES_UNVERIFIED); EQ(SIM.box[3], 12);
}

static void t_rules(void) {
    fresh(110, true);
    CHECK(pm_order_add("nope", 5, -1, "", NULL) != NULL);
    CHECK(pm_order_add("M4x10-SHCS", 0, -1, "", NULL) != NULL);
    CHECK(pm_order_add("M4x10-SHCS", 5, 4, "", NULL) != NULL);
    CHECK(pm_config_set("{\"d1\":19}") != NULL);        // IR 1 cannot be at the very end
    CHECK(pm_config_set("{\"drumRpm10\":5000}") != NULL);
    CHECK(pm_config_set("{\"drumDir\":0}") != NULL);
    CHECK(pm_config_set("{\"drumRpm10\":80,\"bay2\":100}") == NULL);
    EQ(pm_config()->drumRpm10, 80); EQ(pm_config()->bay2, 100);
    CHECK(pm_sku_delete("M4x10-SHCS") != NULL);         // it is in the tray
    CHECK(pm_sku_upsert("M3x8", "M3 x 8 Button Head", 500, true, 100, true) == NULL);
    EQ(pm_sku_find("M3x8")->stock, 500);
    CHECK(pm_sku_upsert("bad id!", "", 0, false, 0, false) != NULL);
    CHECK(pm_jog("drum", 2) == NULL);
    step(5000);
    CHECK(pm_jog("servo", 3) == NULL); EQ(SIM.servo, 155);
    CHECK(pm_jog("servo", 7) != NULL);
}

static void t_save_and_restore(void) {
    fresh(120, true);
    pm_order_add("M4x10-SHCS", 6, -1, "keep me", NULL);
    CHECK(settle(200000));
    set("{\"stripRpm10\":90}");
    CHECK(pm_dirty());
    static pm_persist_t saved;
    pm_export(&saved);
    CHECK(!pm_dirty());
    sim_reset(121);
    pm_init(&SIM_HAL, &saved, true);
    EQ(pm_config()->stripRpm10, 90);
    EQ(pm_hist_count(), 1);
    CHECK(strcmp(last()->note, "keep me") == 0);
    EQ(pm_sku_find("M4x10-SHCS")->stock, 144);
    saved.magic = 0;                                    // a corrupt save must fall back to defaults, not crash
    pm_init(&SIM_HAL, &saved, true);
    EQ(pm_config()->stripRpm10, 120); EQ(pm_hist_count(), 0);
}

static void t_api(void) {
    fresh(130, true);
    static char mem[16384];
    pm_buf_t b; const char *ct;
    pm_buf_init(&b, mem, sizeof mem);
    EQ(pm_api("POST", "/api/order", NULL, "{\"sku\":\"M4x10-SHCS\", \"qty\": 4, \"note\":\"Kit \\\"A\\\" \\u00d7 2\"}", &b, &ct), 200);
    CHECK(strstr(mem, "\"ok\":true") && strstr(mem, "\"id\":1"));
    EQ(pm_api("POST", "/api/order", NULL, "{\"sku\":\"M4x10-SHCS\",\"qty\":\"abc\"}", &b, &ct), 400);
    CHECK(strstr(mem, "\"ok\":false"));
    EQ(pm_api("POST", "/api/order", NULL, "not json", &b, &ct), 400);
    EQ(pm_api("GET", "/api/nothing", NULL, NULL, &b, &ct), 404);
    CHECK(settle(100000));
    EQ(pm_api("GET", "/api/state", "since=0", NULL, &b, &ct), 200);
    CHECK(!b.overflow && strstr(mem, "\"state\":\"idle\"") && strstr(mem, "\"bays\":[{\"state\":\"ready\""));
    EQ(pm_api("GET", "/api/history", NULL, NULL, &b, &ct), 200);
    CHECK(strstr(mem, "Kit \\\"A\\\" \xC3\x97 2") != NULL);
    EQ(pm_api("GET", "/api/history.csv", NULL, NULL, &b, &ct), 200);
    CHECK(strncmp(ct, "text/csv", 8) == 0 && strstr(mem, "1,M4x10-SHCS,4,4,4,0,1,ok,"));
    EQ(pm_api("POST", "/api/config", NULL, "{\"fast\":true,\"unknown\":[1,{\"a\":\"}\"}],\"retry\":8}", &b, &ct), 200);
    EQ(pm_config()->fast, 1); EQ(pm_config()->retry, 8);
    EQ(pm_api("POST", "/api/stock", NULL, "{\"sku\":\"M4x10-SHCS\",\"delta\":-5,\"reason\":\"Damaged\"}", &b, &ct), 200);
    EQ(pm_sku_find("M4x10-SHCS")->stock, 141);
    char tiny[64]; pm_buf_init(&b, tiny, sizeof tiny);
    EQ(pm_api("GET", "/api/state", NULL, NULL, &b, &ct), 500);   // too small a buffer must fail cleanly
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    struct { const char *name; void (*fn)(void); } T[] = {
        { "a plain order of 10", t_basic },               { "a drum that starts empty", t_unprimed },
        { "empty grooves, 20 runs of 40", t_misses },     { "fast mode and the drum-exit sensor", t_fast_and_drop_sensor },
        { "sensors one pocket off", t_sensor_offset },    { "IR 2 misses screws", t_mismatch },
        { "factory default: one box, M4 x 10 and M4 x 25", t_one_box_default },
        { "tray runs empty, refill, resume", t_empty_tray }, { "pause, resume and stop", t_pause_abort },
        { "queue, full bays and changeover", t_queue_bays_changeover }, { "manual start and low stock", t_manual_start_and_stock },
        { "no sensors fitted", t_open_loop },             { "input rules", t_rules },
        { "save and restore", t_save_and_restore },       { "HTTP API", t_api },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        int before = failures;
        T[i].fn();
        printf("%s  %s\n", failures == before ? "ok  " : "FAIL", T[i].name);
    }
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
