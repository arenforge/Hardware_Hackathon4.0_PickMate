// PickMate machine logic. See pm_core.h for the picture of the machine.
//
// One "cycle" is: (maybe) turn the drum one groove so a screw drops into the pocket under it,
// then move the strip one pocket. After each cycle the two IR sensors say whether a screw
// passed them. The core keeps a list of pockets so it knows which ones should hold a screw.
#include "pm_internal.h"
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

pm_s_t PM;

#define K(name, lo, hi, def) { #name, offsetof(pm_config_t, name), lo, hi, def }
const pm_cfgkey_t PM_CFG_KEYS[] = {
    K(drumSteps, 200, 100000, 4096), K(stripSteps, 200, 100000, 4096),
    K(grooves, 1, 24, 6),            K(teeth, 1, 48, 6),
    K(drumRpm10, 10, 300, 100),      K(stripRpm10, 10, 300, 120),
    K(drumDir, -1, 1, 1),            K(stripDir, -1, 1, 1),
    K(fast, 0, 1, 0),
    K(d1, 1, 40, 12),                K(d2, 1, 42, 15),               K(dEnd, 3, 44, 19),
    K(irLow, 0, 1, 1),               K(dropSensor, 0, 1, 0),         K(dropWaitMs, 50, 3000, 350),
    K(jamShakes, 1, 10, 2),          K(retry, 1, 20, 6),             K(settleMs, 100, 5000, 600),
    K(bayCount, 1, PM_BAYS, 1),
    K(bay0, 0, 180, 20),             K(bay1, 0, 180, 65),            K(bay2, 0, 180, 110),   K(bay3, 0, 180, 155),
    K(servoMinUs, 300, 1200, 500),   K(servoMaxUs, 1800, 2700, 2400),
    K(buzzer, 0, 0, 0), K(autostart, 0, 0, 0), K(hold, 0, 0, 0),
    K(beltSteps, 200, 100000, 4096), K(beltRpm10, 10, 300, 120), K(beltDir, -1, 1, 1),
    K(transportAMs, 100, 120000, 10000), K(transportBMs, 100, 120000, 10000),
    K(noFlowMs, 1000, 120000, 2500), K(quietMs, 100, 5000, 600),
    K(jamBackSteps, 1, 512, 64), K(jamForwardSteps, 1, 512, 64),
    K(jamRpm10, 10, 100, 50), K(jamSettleMs, 10, 2000, 100),
    K(sensorActiveMs, 1, 100, 2), K(sensorClearMs, 1, 200, 5),
    K(magazineA, 0, PM_MAX_SKUS, 1), K(magazineB, 0, PM_MAX_SKUS, 2), K(irBLow, 0, 1, 1),
};
const int PM_CFG_NKEYS = (int)(sizeof PM_CFG_KEYS / sizeof PM_CFG_KEYS[0]);

static int32_t *cfg_field(pm_config_t *c, const pm_cfgkey_t *k) { return (int32_t *)((char *)c + k->off); }

void pm_config_defaults(pm_config_t *c) {
    for (int i = 0; i < PM_CFG_NKEYS; i++) *cfg_field(c, &PM_CFG_KEYS[i]) = PM_CFG_KEYS[i].def;
}

// A saved setting that is outside its range goes back to its default. Nothing else is thrown away.
static void config_repair(pm_config_t *c) {
    for (int i = 0; i < PM_CFG_NKEYS; i++) {
        int32_t *v = cfg_field(c, &PM_CFG_KEYS[i]);
        if (*v < PM_CFG_KEYS[i].min || *v > PM_CFG_KEYS[i].max) *v = PM_CFG_KEYS[i].def;
    }
}

static const char *config_check(const pm_config_t *c) {
    for (int i = 0; i < PM_CFG_NKEYS; i++) {
        int32_t v = *cfg_field((pm_config_t *)c, &PM_CFG_KEYS[i]);
        if (v < PM_CFG_KEYS[i].min || v > PM_CFG_KEYS[i].max) return "A setting is out of range";
    }
    if (c->drumDir == 0 || c->stripDir == 0 || c->beltDir == 0) return "Direction must be 1 or -1";
    if (c->d1 + 1 > c->dEnd) return "IR 1 must be at least one pocket before the end of the strip";
    if (c->servoMinUs >= c->servoMaxUs) return "Servo pulse range is the wrong way round";
    return NULL;
}

// ---------------------------------------------------------------- small helpers
static const char *const BAY_NAME[PM_BAYS] = { "Bay 1", "Bay 2", "Bay 3", "Bay 4" };
static const char *bay_name(int bay) {      // for the event log: "the box" when there is only one
    static const char *const LOW[PM_BAYS] = { "bay 1", "bay 2", "bay 3", "bay 4" };
    return PM.cfg.bayCount == 1 ? "the box" : LOW[bay < 0 ? 0 : bay >= PM_BAYS ? PM_BAYS - 1 : bay];
}
static void copy(char *dst, const char *src, size_t n) {
    if (!n) return;
    size_t len = src ? strlen(src) : 0;
    if (len > n - 1) len = n - 1;
    if (len) memmove(dst, src, len);
    dst[len] = 0;
}

void pm_event(int level, const char *fmt, ...) {
    pm_event_t *e = &PM.ev[PM.evSeq % PM_EVENTS];
    e->seq = ++PM.evSeq;
    e->ms = PM.hal ? PM.hal->millis() : 0;
    e->level = (uint8_t)level;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->text, sizeof e->text, fmt, ap);
    va_end(ap);
}

uint32_t pm_epoch(void) {
    if (!PM.epochBase) return 0;
    return PM.epochBase + (PM.hal->millis() - PM.epochAtMs) / 1000;
}
void pm_set_epoch(uint32_t epoch) { PM.epochBase = epoch; PM.epochAtMs = PM.hal->millis(); }

const char *pm_result_name(int r) {
    static const char *N[] = { "ok", "mismatch", "over", "short", "aborted", "unverified" };
    return (r >= 0 && r <= PM_RES_UNVERIFIED) ? N[r] : "ok";
}
const char *pm_state_name(pm_state_t s) {
    static const char *N[] = { "idle", "moving", "running", "flushing", "paused", "fault" };
    return N[s];
}

static pm_sku_t *sku_find(const char *id) {
    if (!id || !*id) return NULL;
    for (int i = 0; i < PM_MAX_SKUS; i++) if (PM.skus[i].used && strcmp(PM.skus[i].id, id) == 0) return &PM.skus[i];
    return NULL;
}
const pm_sku_t *pm_sku_find(const char *id) { return sku_find(id); }

static void move_add(const char *sku, int32_t delta, int32_t after, const char *reason) {
    pm_move_t *m = &PM.moves[PM.moveHead];
    PM.moveHead = (uint16_t)((PM.moveHead + 1) % PM_MOVES);
    if (PM.moveCount < PM_MOVES) PM.moveCount++;
    m->epoch = pm_epoch(); m->delta = delta; m->after = after;
    copy(m->sku, sku, sizeof m->sku); copy(m->reason, reason, sizeof m->reason);
}

static int bay_angle(int bay) {
    const int32_t a[PM_BAYS] = { PM.cfg.bay0, PM.cfg.bay1, PM.cfg.bay2, PM.cfg.bay3 };
    return (int)a[bay < 0 ? 0 : bay >= PM_BAYS ? PM_BAYS - 1 : bay];
}
static void servo_to(int deg) { PM.servoDeg = deg; PM.hal->servo_write(deg); }

// ---------------------------------------------------------------- buzzer
static void beep(int count, uint32_t on_ms, uint32_t off_ms, bool repeat) {
    if (!PM.cfg.buzzer) return;
    PM.bzLeft = count; PM.bzOn = on_ms; PM.bzOff = off_ms; PM.bzRepeat = repeat;
    PM.bzState = true; PM.bzT = PM.hal->millis();
    PM.hal->buzzer(true);
}


// ---------------------------------------------------------------- motion
static uint32_t step_us(int32_t rpm10, int32_t steps_per_rev) {
    uint32_t us = (uint32_t)(600000000LL / ((int64_t)rpm10 * steps_per_rev));
    return us < 600 ? 600 : us;                       // the 28BYJ-48 stalls if stepped faster than this
}
static void count_piece(void) {       // one screw is confirmed to have left the magazine
    PM.ir1++;
    pm_sku_t *s = sku_find(PM.job.sku);
    if (s) { if (s->stock > 0) s->stock--; s->picked++; }
}

static void finish_order(void) {
    int32_t delivered = PM.ir1; // exits observed, not independently verified box arrivals
    pm_result_t r;
    if (PM.abortReq) r = PM_RES_ABORTED;
    else if (PM.stray) r = PM_RES_MISMATCH;
    else if (PM.ir1 > PM.job.qty) r = PM_RES_OVER;
    else if (PM.ir1 < PM.job.qty) r = PM_RES_SHORT;
    else r = PM_RES_UNVERIFIED; // IR3 unused: timed clearance only

    pm_hist_t *h = &PM.hist[PM.histHead];
    PM.histHead = (uint16_t)((PM.histHead + 1) % PM_HIST);
    if (PM.histCount < PM_HIST) PM.histCount++;
    memset(h, 0, sizeof *h);
    h->id = PM.job.id; copy(h->sku, PM.job.sku, sizeof h->sku); copy(h->note, PM.job.note, sizeof h->note);
    h->qty = PM.job.qty; h->ir1 = PM.ir1; h->ir2 = PM.ir2; h->miss = PM.miss;
    h->bay = (int8_t)PM.bay; h->result = (uint8_t)r;
    h->seconds = (PM.hal->millis() - PM.jobStart + 500) / 1000;
    h->epoch = pm_epoch();
    PM.histN++;

    pm_bay_t *b = &PM.bays[PM.bay];
    if (delivered > 0 || r != PM_RES_ABORTED) { b->state = PM_BAY_READY; b->qty = delivered; b->result = (uint8_t)r; }
    else memset(b, 0, sizeof *b);                    // aborted before anything fell in: the bay is still empty

    PM.totalOrders++; PM.totalPieces += (uint32_t)delivered;
    if (PM.ir1 > 0) {
        char why[PM_NOTE_LEN]; snprintf(why, sizeof why, "Order #%u", (unsigned)PM.job.id);
        pm_sku_t *s = sku_find(PM.job.sku);
        move_add(PM.job.sku, -PM.ir1, s ? s->stock : 0, why);
    }

    if (r == PM_RES_OK || r == PM_RES_UNVERIFIED) {
        pm_event(0, "Order #%u done: %ld of %ld in %s", (unsigned)PM.job.id, (long)delivered, (long)PM.job.qty, bay_name(PM.bay));
        beep(1, 120, 80, false);
    } else if (r == PM_RES_ABORTED) {
        pm_event(1, "Order #%u stopped: %ld of %ld in %s", (unsigned)PM.job.id, (long)delivered, (long)PM.job.qty, bay_name(PM.bay));
        beep(2, 120, 120, false);
    } else {
        pm_event(2, "Order #%u needs a recount: IR 1 counted %ld, IR 2 counted %ld, ordered %ld", (unsigned)PM.job.id, (long)PM.ir1, (long)PM.ir2, (long)PM.job.qty);
        beep(3, 600, 250, false);
    }
    pm_sku_t *s = sku_find(PM.job.sku);
    if (s && s->stock <= s->reorder) pm_event(1, "%s is low: %ld left", s->name, (long)s->stock);

    PM.active = false; PM.abortReq = false; PM.pauseReq = false;
    PM.state = PM_IDLE; PM.fault = PM_FAULT_NONE;
    PM.dirty = true;
}

static void raise_fault(pm_fault_t f, const char *text) {
    PM.state = PM_FAULT; PM.fault = f;
    if (f == PM_FAULT_EMPTY) PM.primed = false;
    pm_event(2, "%s", text);
    beep(1, 250, 250, true);
}

static void stop_motors(void) {
    for (int axis = 0; axis < PM_AXIS_COUNT; axis++) PM.hal->stepper_move(axis, 0, 0);
}

// ---------------------------------------------------------------- bench test: keep a motor turning until told to stop
#define RUN_CHUNK  1024          // half-steps asked for at a time; the next lot is asked for as soon as these are done
#define RUN_MAX_MS 120000u       // a test that was forgotten stops by itself
static void axis_drive(int axis, int32_t *dir, int32_t *rpm10, int32_t *steps) {
    const int32_t dirs[PM_AXIS_COUNT] = { PM.cfg.drumDir, PM.cfg.stripDir, PM.cfg.beltDir };
    const int32_t speeds[PM_AXIS_COUNT] = { PM.cfg.drumRpm10, PM.cfg.stripRpm10, PM.cfg.beltRpm10 };
    const int32_t turns[PM_AXIS_COUNT] = { PM.cfg.drumSteps, PM.cfg.stripSteps, PM.cfg.beltSteps };
    *dir = dirs[axis]; *rpm10 = speeds[axis]; *steps = turns[axis];
}
static void run_stop_all(void) {
    for (int axis = 0; axis < PM_AXIS_COUNT; axis++)
        if (PM.run_dir[axis]) { PM.run_dir[axis] = 0; PM.hal->stepper_move(axis, 0, 0); }
}
static void run_tick(uint32_t now) {
    for (int axis = 0; axis < PM_AXIS_COUNT; axis++) {
        if (!PM.run_dir[axis]) continue;
        if (PM.active || now - PM.run_at[axis] >= RUN_MAX_MS) { PM.run_dir[axis] = 0; PM.hal->stepper_move(axis, 0, 0); continue; }
        if (PM.hal->stepper_busy(axis)) continue;
        int32_t dir, rpm10, steps;
        axis_drive(axis, &dir, &rpm10, &steps);
        PM.hal->stepper_move(axis, RUN_CHUNK * PM.run_dir[axis] * dir, step_us(rpm10, steps));
    }
}

static int source_for(const char *sku) {
    const int32_t assigned[2] = { PM.cfg.magazineA, PM.cfg.magazineB };
    for (int source = 0; source < 2; source++) {
        int32_t index = assigned[source] - 1;
        if (index >= 0 && index < PM_MAX_SKUS && PM.skus[index].used &&
            strcmp(PM.skus[index].id, sku) == 0) return source;
    }
    return -1;
}

static void try_start_next(void) {
    if (!PM.qlen) { PM.wait = PM_WAIT_NONE; PM.startReq = false; return; }
    if (!PM.startReq) { PM.wait = PM_WAIT_START; return; }
    const pm_order_t *order = &PM.queue[0];
    int source = source_for(order->sku);
    if (source < 0) { PM.wait = PM_WAIT_CHANGEOVER; return; }
    const pm_sku_t *sku = sku_find(order->sku);
    if (!sku || sku->stock < order->qty) { PM.wait = PM_WAIT_STOCK; return; }
    int bay = order->bay;
    if (bay < 0) for (int i = 0; i < PM.cfg.bayCount; i++)
        if (PM.bays[i].state == PM_BAY_FREE) { bay = i; break; }
    if (bay < 0 || bay >= PM.cfg.bayCount || PM.bays[bay].state != PM_BAY_FREE) {
        PM.wait = PM_WAIT_BAYS; return;
    }
    if (PM.hal->ir_level(PM_IR_1) || PM.hal->ir_level(PM_IR_2)) {
        PM.wait = PM_WAIT_START; PM.startReq = false;
        pm_event(2, "Clear both exit sensors before Start"); return;
    }
    PM.job = *order;
    memmove(PM.queue, PM.queue + 1, sizeof(pm_order_t) * (size_t)(--PM.qlen));
    PM.dropper = source; PM.bay = bay; PM.active = true; PM.startReq = false;
    PM.abortReq = PM.pauseReq = false;
    PM.recovery_phase = PM.recovery_attempt = 0;
    PM.ir1 = PM.ir2 = PM.steps = PM.miss = PM.stray = 0;
    PM.hal->ir_take(PM_IR_1); PM.hal->ir_take(PM_IR_2);
    pm_bay_t *box = &PM.bays[bay];
    box->state = PM_BAY_FILLING; box->orderId = PM.job.id;
    copy(box->sku, PM.job.sku, sizeof box->sku);
    box->qty = 0; box->result = PM_RES_UNVERIFIED;
    PM.jobStart = PM.phaseT = PM.hal->millis();
    servo_to(bay_angle(bay));
    PM.state = PM_MOVING; PM.wait = PM_WAIT_NONE; PM.dirty = true;
    pm_event(0, "Dropper %c: order #%u, target %ld", 'A' + source,
             (unsigned)PM.job.id, (long)PM.job.qty);
}

void pm_tick(void) {
    uint32_t now = PM.hal->millis();
    uint32_t edges[2] = { 0, 0 };
    // 32-bit millisecond elapsed arithmetic supports intervals below half the wrap range.
    for (int channel = 0; channel < 2; channel++) {
        bool raw = PM.hal->ir_level(channel == 0 ? PM_IR_1 : PM_IR_2);
        if (raw != PM.sensor_raw[channel]) {
            PM.sensor_raw[channel] = raw; PM.sensor_since[channel] = now;
        }
        uint32_t stable = now - PM.sensor_since[channel];
        if (!raw && stable >= (uint32_t)PM.cfg.sensorClearMs) PM.sensor_armed[channel] = true;
        if (raw && PM.sensor_armed[channel] && stable >= (uint32_t)PM.cfg.sensorActiveMs) {
            PM.sensor_armed[channel] = false; edges[channel] = 1;
        }
        PM.hal->ir_take(channel == 0 ? PM_IR_1 : PM_IR_2); // discard unqualified raw diagnostics
    }
    if (PM.active) {
        uint32_t selected = edges[PM.dropper];
        if (selected > 999u) {
            stop_motors(); PM.stray++;
            raise_fault(PM_FAULT_MOTOR, "Exit event burst: count uncertain; abort and inspect");
            selected = 0;
        }
        if (selected) {
            for (uint32_t i = 0; i < selected; i++) count_piece();
            PM.flow_at = now; PM.quiet_at = now; PM.dirty = true;
            if (!PM.recovery_phase) PM.recovery_attempt = 0;     // screws are flowing again: the next stall starts from try 1
        }
        if (edges[1 - PM.dropper] || PM.ir1 > PM.job.qty ||
            (selected && (PM.state == PM_PAUSED || PM.state == PM_MOVING))) {
            stop_motors(); PM.stray++;
            raise_fault(PM_FAULT_MOTOR, "Unexpected exit count: inspect belt and recount box");
        }
    }
    run_tick(now);
    switch (PM.state) {
    case PM_IDLE: try_start_next(); break;
    case PM_MOVING:
        if (now - PM.phaseT >= (uint32_t)PM.cfg.settleMs) {
            PM.state = PM_RUNNING; PM.flow_at = now;
            pm_event(0, "Dispensing: belt and dropper enabled");
        }
        break;
    case PM_RUNNING:
        if (PM.ir1 >= PM.job.qty) {
            PM.hal->stepper_move(PM.dropper, 0, 0);
            PM.transport_at = now; PM.phase = 1; PM.state = PM_FLUSHING;
            PM.recovery_phase = 0;
            pm_event(0, "Target reached: dropper stopped, belt tail running");
        } else {
            int32_t steps = PM.dropper == 0 ? PM.cfg.drumSteps : PM.cfg.stripSteps;
            int32_t dir = PM.dropper == 0 ? PM.cfg.drumDir : PM.cfg.stripDir;
            bool busy = PM.hal->stepper_busy(PM.dropper);
            if (PM.recovery_phase == 1 && !busy) {
                PM.recovery_phase = 2; PM.recovery_at = now;
            } else if (PM.recovery_phase == 2 && now - PM.recovery_at >= (uint32_t)PM.cfg.jamSettleMs) {
                PM.hal->stepper_move(PM.dropper, PM.cfg.jamForwardSteps * dir, step_us(PM.cfg.jamRpm10, steps));
                PM.recovery_phase = 3;
            } else if (PM.recovery_phase == 3 && !busy) {         // one back-and-forward shake is done
                if (--PM.recovery_left > 0 && PM.ir1 == PM.recovery_from) {
                    PM.recovery_phase = 4; PM.recovery_at = now;  // nothing came out: pause, then shake again
                } else {
                    if (PM.ir1 != PM.recovery_from) PM.recovery_attempt = 0;   // it came free
                    PM.recovery_phase = 0; PM.flow_at = now;
                }
            } else if (PM.recovery_phase == 4 && now - PM.recovery_at >= (uint32_t)PM.cfg.jamSettleMs) {
                PM.hal->stepper_move(PM.dropper, -PM.cfg.jamBackSteps * dir, step_us(PM.cfg.jamRpm10, steps));
                PM.recovery_phase = 1;
            } else if (!PM.recovery_phase && now - PM.flow_at >= (uint32_t)PM.cfg.noFlowMs) {
                PM.hal->stepper_move(PM.dropper, 0, 0);
                if (PM.recovery_attempt >= 3) {
                    stop_motors();
                    raise_fault(PM_FAULT_EMPTY, "No screws after 3 recovery attempts: inspect magazine");
                } else {
                    PM.recovery_attempt++;
                    PM.recovery_left = (int)PM.cfg.jamShakes; PM.recovery_from = PM.ir1;
                    PM.hal->stepper_move(PM.dropper, -PM.cfg.jamBackSteps * dir, step_us(PM.cfg.jamRpm10, steps));
                    PM.recovery_phase = 1;
                    pm_event(1, "No flow: recovery attempt %d of 3", PM.recovery_attempt);
                }
            } else if (!PM.recovery_phase && !busy) {
                int32_t rpm = PM.dropper == 0 ? PM.cfg.drumRpm10 : PM.cfg.stripRpm10;
                PM.hal->stepper_move(PM.dropper, 8 * dir, step_us(rpm, steps));
                PM.steps += 8;
            }
        }
        if (PM.state == PM_RUNNING && !PM.hal->stepper_busy(PM_AXIS_BELT))
            PM.hal->stepper_move(PM_AXIS_BELT, 64 * PM.cfg.beltDir,
                                 step_us(PM.cfg.beltRpm10, PM.cfg.beltSteps));
        break;
    case PM_FLUSHING: {
        uint32_t duration = (uint32_t)(PM.dropper == 0 ? PM.cfg.transportAMs : PM.cfg.transportBMs);
        if (PM.phase == 0 && now - PM.quiet_at >= (uint32_t)PM.cfg.quietMs) {
            PM.transport_at = now; PM.phase = 1;
        }
        if (PM.phase == 1) {
            if (now - PM.transport_at >= duration) {
                stop_motors(); finish_order(); // no downstream sensor: never fabricate a second count
            } else if (!PM.hal->stepper_busy(PM_AXIS_BELT)) {
                PM.hal->stepper_move(PM_AXIS_BELT, 8 * PM.cfg.beltDir,
                                     step_us(PM.cfg.beltRpm10, PM.cfg.beltSteps));
            }
        }
        break;
    }
    case PM_PAUSED:
    case PM_FAULT: break;
    }
    PM.hal->led(PM.state == PM_FAULT ? (now / 150) % 2 == 0 : true);
}

// ---------------------------------------------------------------- commands
const char *pm_order_add(const char *sku, int32_t qty, int bay, const char *note, uint16_t *id_out) {
    if (!sku_find(sku)) return "Unknown screw type";
    if (qty < 1 || qty > 999) return "Quantity must be between 1 and 999";
    if (bay < -1 || bay >= PM.cfg.bayCount) return PM.cfg.bayCount == 1 ? "This machine fills one box. Leave the bay on automatic" : "That bay is switched off in the settings";
    if (PM.qlen >= PM_MAX_QUEUE) return "The queue is full. Wait for an order to finish";
    pm_order_t *o = &PM.queue[PM.qlen++];
    memset(o, 0, sizeof *o);
    o->id = PM.nextOrderId++;
    if (PM.nextOrderId == 0) PM.nextOrderId = 1;
    copy(o->sku, sku, sizeof o->sku); copy(o->note, note, sizeof o->note);
    o->qty = qty; o->bay = (int8_t)bay;
    if (id_out) *id_out = o->id;
    pm_event(0, "Order #%u queued: %ld x %s", (unsigned)o->id, (long)qty, sku);
    PM.dirty = true;
    return NULL;
}

const char *pm_order_cancel(uint16_t id) {
    for (int i = 0; i < PM.qlen; i++) if (PM.queue[i].id == id) {
        memmove(&PM.queue[i], &PM.queue[i + 1], sizeof(pm_order_t) * (size_t)(PM.qlen - i - 1));
        PM.qlen--;
        pm_event(0, "Order #%u removed from the queue", (unsigned)id);
        return NULL;
    }
    if (PM.active && PM.job.id == id) return "That order is running. Use Stop instead";
    return "No such order in the queue";
}

const char *pm_control(const char *action) {
    if (!action) return "Missing action";
    if (strcmp(action, "start") == 0) {
        if (PM.active) return "An order is already active";
        for (int axis = 0; axis < PM_AXIS_COUNT; axis++)
            if (PM.hal->stepper_busy(axis)) return "A motor is still moving";
        if (!PM.qlen) return "The queue is empty";
        for (int axis = 0; axis < PM_AXIS_COUNT; axis++)
            if (PM.run_dir[axis]) return "Stop the motor test first";
        PM.startReq = true; return NULL;
    }
    if (strcmp(action, "stop") == 0 || strcmp(action, "abort") == 0) {
        run_stop_all(); stop_motors(); PM.startReq = false;
        if (PM.active) {
            PM.abortReq = true; PM.stray++;
            finish_order();
            pm_event(1, "Stopped: inspect and clear belt before next order");
        }
        return NULL;
    }
    if (strcmp(action, "pause") == 0) {
        if (!PM.active || PM.state == PM_FAULT || PM.state == PM_PAUSED) return "Nothing to pause";
        stop_motors(); PM.resumeTo = PM.state; PM.state = PM_PAUSED;
        pm_event(1, "Paused: inspect material before continuing"); return NULL;
    }
    if (strcmp(action, "resume") == 0) {
        if (PM.state != PM_PAUSED || PM.stray) return "Abort and reconcile this batch before restarting";
        if (PM.hal->ir_level(PM_IR_1) || PM.hal->ir_level(PM_IR_2)) return "Clear exit sensors first";
        if (PM.resumeTo == PM_FLUSHING || PM.resumeTo == PM_MOVING)
            return "Transport or box position uncertain: abort and inspect";
        PM.flow_at = PM.hal->millis(); PM.recovery_phase = 0;
        PM.state = PM_RUNNING; return NULL;
    }
    if (strcmp(action, "ack") == 0 || strcmp(action, "mute") == 0) return NULL;
    return "Unknown action";
}

const char *pm_bay_clear(int bay) {
    if (bay < -1 || bay >= PM_BAYS) return "There is no such bay";
    for (int i = 0; i < PM_BAYS; i++) {
        if (bay >= 0 && i != bay) continue;
        if (PM.bays[i].state == PM_BAY_FILLING) { if (bay >= 0) return "That bay is being filled right now"; continue; }
        if (PM.bays[i].state == PM_BAY_READY && i < PM.cfg.bayCount) pm_event(0, "%s emptied (order #%u)", PM.cfg.bayCount == 1 ? "Box" : BAY_NAME[i], (unsigned)PM.bays[i].orderId);
        memset(&PM.bays[i], 0, sizeof PM.bays[i]);
    }
    PM.dirty = true;
    return NULL;
}

const char *pm_load(const char *sku) {
    const pm_sku_t *s = sku_find(sku);
    if (!s) return "Unknown screw type";
    if (PM.active) return "Wait for the running order to finish before changing the magazine";
    copy(PM.loaded, sku, sizeof PM.loaded);
    PM.primed = false;
    pm_event(0, "Magazine loaded with %s", s->name);
    PM.dirty = true;
    return NULL;
}

const char *pm_stock(const char *sku, int32_t value, bool is_delta, const char *reason) {
    pm_sku_t *s = sku_find(sku);
    if (!s) return "Unknown screw type";
    if (PM.active) return "Stop the order before changing stock";
    int64_t sum = is_delta ? (int64_t)s->stock + value : value;
    if (sum < 0 || sum > 1000000) return "Stock must be between 0 and 1,000,000";
    int32_t after = (int32_t)sum;
    int32_t delta = after - s->stock;
    s->stock = after;
    move_add(sku, delta, after, (reason && *reason) ? reason : (is_delta ? "Refill" : "Stock count"));
    pm_event(0, "%s stock is now %ld", s->name, (long)after);
    PM.dirty = true;
    return NULL;
}

const char *pm_sku_upsert(const char *id, const char *name, int32_t stock, bool has_stock, int32_t reorder, bool has_reorder) {
    if (!id || !*id) return "The screw needs a short code";
    for (const char *p = id; *p; p++)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '-' || *p == '_' || *p == '.'))
            return "Use only letters, numbers, - _ . in the code";
    if (strlen(id) >= PM_ID_LEN) return "The code is too long (15 characters at most)";
    if ((has_stock && (stock < 0 || stock > 1000000)) || (has_reorder && (reorder < 0 || reorder > 1000000))) return "Stock must be between 0 and 1,000,000";
    pm_sku_t *s = sku_find(id);
    if (!s) {
        for (int i = 0; i < PM_MAX_SKUS && !s; i++) if (!PM.skus[i].used) s = &PM.skus[i];
        if (!s) return "The list is full (8 screw types)";
        memset(s, 0, sizeof *s);
        s->used = 1; copy(s->id, id, sizeof s->id); copy(s->name, id, sizeof s->name);
    }
    if (name && *name) copy(s->name, name, sizeof s->name);
    if (has_stock && stock != s->stock) { move_add(id, stock - s->stock, stock, "Stock count"); s->stock = stock; }
    if (has_reorder) s->reorder = reorder;
    PM.dirty = true;
    return NULL;
}

const char *pm_sku_delete(const char *id) {
    pm_sku_t *s = sku_find(id);
    if (!s) return "Unknown screw type";
    if ((PM.cfg.magazineA > 0 && s == &PM.skus[PM.cfg.magazineA - 1]) ||
        (PM.cfg.magazineB > 0 && s == &PM.skus[PM.cfg.magazineB - 1])) return "Unassign the magazine before deleting this screw";
    if (strcmp(PM.loaded, id) == 0) return "That screw is in the magazine. Load another one first";
    if (PM.active && strcmp(PM.job.sku, id) == 0) return "That screw is being picked right now";
    for (int i = 0; i < PM.qlen; i++) if (strcmp(PM.queue[i].sku, id) == 0) return "There are waiting orders for that screw";
    memset(s, 0, sizeof *s);
    PM.dirty = true;
    return NULL;
}

const char *pm_jog(const char *axis, int32_t n) {
    if (!axis) return "Missing axis";
    if (PM.active) return "Stop the order before manual motion";
    // m1run, m2run, m3run keep that motor turning: n is 1 for forward, -1 for back, 0 to stop
    if (strlen(axis) == 5 && axis[0] == 'm' && axis[1] >= '1' && axis[1] <= '3' && strcmp(axis + 2, "run") == 0) {
        int motor = axis[1] - '1';
        if (n < -1 || n > 1) return "Use 1 for forward, -1 for back, 0 to stop";
        if (n && PM.hal->stepper_busy(motor) && !PM.run_dir[motor]) return "That motor is still moving";
        PM.hal->stepper_move(motor, 0, 0);            // stops it, and makes a change of direction take effect at once
        PM.run_dir[motor] = (int8_t)n; PM.run_at[motor] = PM.hal->millis();
        return NULL;
    }
    for (int motor = 0; motor < PM_AXIS_COUNT; motor++)
        if (PM.hal->stepper_busy(motor)) return "A motor is still moving";
    int motor = strcmp(axis, "m1") == 0 ? 0 : strcmp(axis, "m2") == 0 ? 1 : strcmp(axis, "m3") == 0 ? 2 : -1;
    if (motor >= 0) {
        if (!n || n < -512 || n > 512) return "Move 1 to 512 half-steps in either direction";
        int32_t dir, rpm10, steps;
        axis_drive(motor, &dir, &rpm10, &steps);
        PM.hal->stepper_move(motor, n * dir, step_us(rpm10, steps));
        return NULL;
    }
    if (strcmp(axis, "servodeg") == 0) {
        if (n < 0 || n > 180) return "Angle must be 0 to 180";
        servo_to((int)n); return NULL;
    }
    return "Use m1, m2, m3, m1run, m2run, m3run or servodeg";
}

const char *pm_config_set(const char *body) {
    if (PM.active) return "Wait for the running order to finish before changing settings";
    pm_config_t c = PM.cfg;
    int found = 0;
    for (int i = 0; i < PM_CFG_NKEYS; i++) {
        int32_t v;
        if (!pm_json_int(body, PM_CFG_KEYS[i].key, &v)) continue;
        if (v < PM_CFG_KEYS[i].min || v > PM_CFG_KEYS[i].max) {
            static char msg[80];
            snprintf(msg, sizeof msg, "%s must be between %ld and %ld", PM_CFG_KEYS[i].key, (long)PM_CFG_KEYS[i].min, (long)PM_CFG_KEYS[i].max);
            return msg;
        }
        *cfg_field(&c, &PM_CFG_KEYS[i]) = v; found++;
    }
    if (!found) return "No known setting in the request";
    const char *err = config_check(&c);
    if (err) return err;
    PM.cfg = c; PM.cfgN++; PM.dirty = true;
    PM.drumAcc = PM.stripAcc = 0;
    for (int i = c.bayCount; i < PM_BAYS; i++) memset(&PM.bays[i], 0, sizeof PM.bays[i]);   // bays that are switched off hold nothing
    return NULL;
}

// ---------------------------------------------------------------- lifecycle
static void seed_sku(int i, const char *id, const char *name, int32_t stock, int32_t reorder) {
    pm_sku_t *s = &PM.skus[i];
    memset(s, 0, sizeof *s);
    s->used = 1; copy(s->id, id, sizeof s->id); copy(s->name, name, sizeof s->name);
    s->stock = stock; s->reorder = reorder;
}

void pm_init(const pm_hal_t *hal, const pm_persist_t *saved, bool simulated) {
    memset(&PM, 0, sizeof PM);
    PM.hal = hal; PM.sim = simulated;
    bool ok = saved && saved->magic == PM_PERSIST_MAGIC && saved->size == sizeof(pm_persist_t);
    if (ok) {
        PM.cfg = saved->cfg;
        config_repair(&PM.cfg);
        if (config_check(&PM.cfg)) pm_config_defaults(&PM.cfg);   // settings that contradict each other: factory settings, but stock and orders are kept
        memcpy(PM.skus, saved->skus, sizeof PM.skus);
        memcpy(PM.hist, saved->hist, sizeof PM.hist);
        PM.histHead = (uint16_t)(saved->histHead % PM_HIST); PM.histCount = saved->histCount > PM_HIST ? PM_HIST : saved->histCount;
        memcpy(PM.moves, saved->moves, sizeof PM.moves);
        PM.moveHead = (uint16_t)(saved->moveHead % PM_MOVES); PM.moveCount = saved->moveCount > PM_MOVES ? PM_MOVES : saved->moveCount;
        memcpy(PM.bays, saved->bays, sizeof PM.bays);
        copy(PM.loaded, saved->loaded, sizeof PM.loaded);
        PM.nextOrderId = saved->nextOrderId ? saved->nextOrderId : 1;
        PM.totalOrders = saved->totalOrders; PM.totalPieces = saved->totalPieces;
        for (int i = 0; i < PM_MAX_SKUS; i++) { PM.skus[i].id[PM_ID_LEN - 1] = 0; PM.skus[i].name[PM_NAME_LEN - 1] = 0; }
        for (int i = 0; i < PM_BAYS; i++) {
            if (PM.bays[i].state > PM_BAY_READY || i >= PM.cfg.bayCount) memset(&PM.bays[i], 0, sizeof PM.bays[i]);
            if (PM.bays[i].state == PM_BAY_FILLING) { PM.bays[i].state = PM_BAY_READY; PM.bays[i].result = PM_RES_ABORTED; }  // power was cut mid-order
        }
        if (!sku_find(PM.loaded)) PM.loaded[0] = 0;
    } else {
        pm_config_defaults(&PM.cfg);
        // The magazine is made for the M4 diameter and takes any length. These are the two the team has.
        seed_sku(0, "M4x10", "M4 x 10 mm", 0, 5);
        seed_sku(1, "M4x25", "M4 x 25 mm", 0, 5);
        copy(PM.loaded, "M4x10", sizeof PM.loaded);
        PM.nextOrderId = 1;
    }
    PM.histN = PM.totalOrders;
    PM.cfgN = 1;
    PM.state = PM_IDLE;
    copy(PM.netMode, "none", sizeof PM.netMode);
    PM.dropper = -1; // never command servo motion at boot
    hal->buzzer(false);
    pm_event(0, ok ? "PickMate %s ready" : "PickMate %s ready with factory settings", PM_FW_VERSION);
}

bool pm_dirty(void) { return PM.dirty; }

void pm_export(pm_persist_t *out) {
    memset(out, 0, sizeof *out);
    out->magic = PM_PERSIST_MAGIC; out->size = sizeof *out;
    out->cfg = PM.cfg;
    memcpy(out->skus, PM.skus, sizeof PM.skus);
    memcpy(out->hist, PM.hist, sizeof PM.hist);
    out->histHead = PM.histHead; out->histCount = PM.histCount;
    memcpy(out->moves, PM.moves, sizeof PM.moves);
    out->moveHead = PM.moveHead; out->moveCount = PM.moveCount;
    memcpy(out->bays, PM.bays, sizeof PM.bays);
    copy(out->loaded, PM.loaded, sizeof out->loaded);
    out->nextOrderId = PM.nextOrderId;
    out->totalOrders = PM.totalOrders; out->totalPieces = PM.totalPieces;
    PM.dirty = false;
}

void pm_set_net(const char *mode, const char *ip, const char *ssid, const char *sta, const char *staIp) {
    copy(PM.netMode, mode, sizeof PM.netMode); copy(PM.netIp, ip, sizeof PM.netIp);
    copy(PM.netSsid, ssid, sizeof PM.netSsid); copy(PM.netSta, sta, sizeof PM.netSta); copy(PM.netStaIp, staIp, sizeof PM.netStaIp);
}

void pm_status(pm_status_t *o) {
    o->recovery = PM.recovery_phase; o->attempt = PM.recovery_attempt;
    o->belt_tail_ms = 0;
    if (PM.state == PM_FLUSHING) {
        uint32_t duration = (uint32_t)(PM.dropper == 0 ? PM.cfg.transportAMs : PM.cfg.transportBMs);
        uint32_t elapsed = PM.hal->millis() - PM.transport_at;
        if (elapsed < duration) o->belt_tail_ms = duration - elapsed;
    }
    o->dropper = PM.dropper;
    o->state = PM.state; o->fault = PM.fault; o->wait = PM.wait;
    o->active = PM.active; o->orderId = PM.active ? PM.job.id : 0;
    o->target = PM.active ? PM.job.qty : 0;
    o->dropped = PM.steps - PM.miss; o->ir1 = PM.ir1; o->ir2 = PM.ir2; o->miss = PM.miss; o->stray = PM.stray;
    o->bay = PM.bay; o->cycle = PM.cycle; o->queueLen = PM.qlen;
}
const pm_config_t *pm_config(void) { return &PM.cfg; }
const char *pm_loaded(void) { return PM.loaded; }
const pm_bay_t *pm_bay(int bay) { return bay >= 0 && bay < PM_BAYS ? &PM.bays[bay] : NULL; }
int pm_hist_count(void) { return PM.histCount; }
const pm_hist_t *pm_hist_at(int k) {
    if (k < 0 || k >= PM.histCount) return NULL;
    return &PM.hist[(PM.histHead + PM_HIST - 1 - k) % PM_HIST];
}
