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
    K(verify, 0, 2, 2),              K(retry, 1, 20, 6),             K(settleMs, 100, 5000, 600),
    K(bayCount, 1, PM_BAYS, 1),
    K(bay0, 0, 180, 20),             K(bay1, 0, 180, 65),            K(bay2, 0, 180, 110),   K(bay3, 0, 180, 155),
    K(servoMinUs, 300, 1200, 500),   K(servoMaxUs, 1800, 2700, 2400),
    K(buzzer, 0, 1, 1),              K(autostart, 0, 1, 1),          K(hold, 0, 1, 0),
};
const int PM_CFG_NKEYS = (int)(sizeof PM_CFG_KEYS / sizeof PM_CFG_KEYS[0]);

static int32_t *cfg_field(pm_config_t *c, const pm_cfgkey_t *k) { return (int32_t *)((char *)c + k->off); }

void pm_config_defaults(pm_config_t *c) {
    for (int i = 0; i < PM_CFG_NKEYS; i++) *cfg_field(c, &PM_CFG_KEYS[i]) = PM_CFG_KEYS[i].def;
}

static const char *config_check(const pm_config_t *c) {
    for (int i = 0; i < PM_CFG_NKEYS; i++) {
        int32_t v = *cfg_field((pm_config_t *)c, &PM_CFG_KEYS[i]);
        if (v < PM_CFG_KEYS[i].min || v > PM_CFG_KEYS[i].max) return "A setting is out of range";
    }
    if (c->drumDir == 0 || c->stripDir == 0) return "Direction must be 1 or -1";
    if (c->d1 + 1 > c->dEnd) return "IR 1 must be at least one pocket before the end of the strip";
    if (c->verify == 2 && (c->d2 < c->d1 || c->d2 + 1 > c->dEnd)) return "IR 2 must sit after IR 1 and at least one pocket before the end";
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
static void beep_stop(void) { PM.bzLeft = 0; PM.bzRepeat = false; PM.bzState = false; PM.hal->buzzer(false); }
static void beep_tick(uint32_t now) {
    if (PM.bzLeft <= 0) return;
    if (PM.bzState && now - PM.bzT >= PM.bzOn) {
        PM.bzState = false; PM.bzT = now; PM.hal->buzzer(false);
        if (!PM.bzRepeat && --PM.bzLeft <= 0) return;
    } else if (!PM.bzState && now - PM.bzT >= PM.bzOff) {
        PM.bzState = true; PM.bzT = now; PM.hal->buzzer(true);
    }
}

// ---------------------------------------------------------------- motion
static uint32_t step_us(int32_t rpm10, int32_t steps_per_rev) {
    uint32_t us = (uint32_t)(600000000LL / ((int64_t)rpm10 * steps_per_rev));
    return us < 600 ? 600 : us;                       // the 28BYJ-48 stalls if stepped faster than this
}
// Steps for one groove or one pocket. The remainder is carried over so 4096 / 6 never drifts.
static int32_t slot_steps(int32_t *acc, int32_t steps_per_rev, int32_t slots) {
    *acc += steps_per_rev;
    int32_t n = *acc / slots;
    *acc -= n * slots;
    return n;
}
static void move_drum_slot(int dir) {
    int32_t n = slot_steps(&PM.drumAcc, PM.cfg.drumSteps, PM.cfg.grooves);
    uint32_t us = step_us(PM.cfg.drumRpm10, PM.cfg.drumSteps);
    PM.hal->stepper_move(PM_AXIS_DRUM, n * dir * PM.cfg.drumDir, us);
    PM.drumSlots += (uint32_t)dir;
    uint32_t ms = (uint32_t)((uint64_t)n * us / 1000);
    if (ms * 3 + 2000 > PM.moveLimitMs) PM.moveLimitMs = ms * 3 + 2000;
}
static void move_strip_slot(int dir) {
    int32_t n = slot_steps(&PM.stripAcc, PM.cfg.stripSteps, PM.cfg.teeth);
    uint32_t us = step_us(PM.cfg.stripRpm10, PM.cfg.stripSteps);
    PM.hal->stepper_move(PM_AXIS_STRIP, n * dir * PM.cfg.stripDir, us);
    uint32_t ms = (uint32_t)((uint64_t)n * us / 1000);
    if (ms * 3 + 2000 > PM.moveLimitMs) PM.moveLimitMs = ms * 3 + 2000;
}

// ---------------------------------------------------------------- one order
static int pending(void) {            // screws dropped that IR 1 has not judged yet
    int n = 0;
    for (int i = 0; i <= PM.cfg.d1 + 1 && i < PM_MAX_POCKETS; i++)
        if ((PM.pk[i] & PK_EXPECT) && !(PM.pk[i] & PK_SEEN1)) n++;
    return n;
}
static bool need_more(void) { return !PM.abortReq && PM.ir1 + pending() < PM.job.qty; }
static bool strip_empty(void) {
    for (int i = 0; i <= PM.cfg.dEnd && i < PM_MAX_POCKETS; i++)
        if (PM.pk[i] & (PK_EXPECT | PK_SEEN1)) return false;
    return true;
}

static void count_piece(void) {       // one screw is confirmed to have left the magazine
    PM.ir1++;
    pm_sku_t *s = sku_find(PM.job.sku);
    if (s) { if (s->stock > 0) s->stock--; s->picked++; }
}

// Finds the pocket a sensor hit belongs to: the expected pocket, or its neighbour if the sensor sits one pocket off.
// The pocket furthest along is tried first, because it gets no later chance to be seen.
static int match(int d, uint8_t want, uint8_t without) {
    const int order[3] = { d + 1, d, d - 1 };
    for (int k = 0; k < 3; k++) {
        int i = order[k];
        if (i < 0 || i >= PM_MAX_POCKETS) continue;
        if ((PM.pk[i] & want) && !(PM.pk[i] & without)) return i;
    }
    return -1;
}

static void after_strip_move(void) {
    const pm_config_t *c = &PM.cfg;
    memmove(&PM.pk[1], &PM.pk[0], PM_MAX_POCKETS - 1);
    PM.pk[0] = 0;
    for (int i = c->dEnd + 1; i < PM_MAX_POCKETS; i++) PM.pk[i] = 0;   // these have fallen into the box
    PM.cycle++;

    bool h1 = PM.hal->ir_take(PM_IR_1) > 0;
    bool h2 = PM.hal->ir_take(PM_IR_2) > 0;

    if (c->verify >= 1) {
        if (h1) {
            int i = match(c->d1, PK_EXPECT, PK_SEEN1);
            if (i >= 0) { PM.pk[i] |= PK_SEEN1; PM.consec = 0; PM.primed = true; }
            else { PM.pk[c->d1] |= PK_SEEN1 | PK_STRAY; PM.stray++; pm_event(1, "IR 1 saw a screw that was not expected"); }
            count_piece();
        }
        int late = c->d1 + 1;
        if ((PM.pk[late] & PK_EXPECT) && !(PM.pk[late] & PK_SEEN1)) {
            if (!(PM.pk[late] & PK_DOUBT)) PM.consec++;   // pockets filled before a refill are known to be empty
            PM.pk[late] = PK_MISSED;
            PM.miss++;
            pm_event(1, "Empty groove: nothing reached IR 1, dropping one more");
        }
    } else if ((PM.pk[c->d1] & PK_EXPECT) && !(PM.pk[c->d1] & PK_SEEN1)) {
        PM.pk[c->d1] |= PK_SEEN1;                    // not verifying: take the drum's word for it
        count_piece();
    }

    if (c->verify == 2) {
        if (h2) {
            int i = match(c->d2, PK_SEEN1, PK_SEEN2);
            if (i >= 0) PM.pk[i] |= PK_SEEN2;
            else pm_event(1, "IR 2 saw a screw that IR 1 did not");
            PM.ir2++;
        }
    } else if ((PM.pk[c->d2] & PK_SEEN1) && !(PM.pk[c->d2] & PK_SEEN2)) {
        PM.pk[c->d2] |= PK_SEEN2;
        PM.ir2++;
    }
}

static void finish_order(void) {
    const pm_config_t *c = &PM.cfg;
    int32_t delivered = c->verify == 2 ? PM.ir2 : PM.ir1;
    pm_result_t r;
    if (PM.abortReq) r = PM_RES_ABORTED;
    else if (c->verify == 0) r = PM_RES_UNVERIFIED;
    else if (c->verify == 2 && PM.ir1 != PM.ir2) r = PM_RES_MISMATCH;
    else if (PM.ir1 > PM.job.qty) r = PM_RES_OVER;
    else if (PM.ir1 < PM.job.qty) r = PM_RES_SHORT;
    else r = PM_RES_OK;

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

static void run_cycle(uint32_t now) {
    const pm_config_t *c = &PM.cfg;
    switch (PM.phase) {
    case PH_DECIDE: {
        if (PM.pauseReq) {
            PM.pauseReq = false; PM.resumeTo = PM.state; PM.state = PM_PAUSED;
            pm_event(0, "Paused");
            return;
        }
        bool need = need_more();
        if (!need && strip_empty()) { finish_order(); return; }
        // A drum that was just filled turns half a turn before its first screw reaches the bottom.
        int32_t limit = c->retry + (PM.primed ? 0 : (c->grooves + 1) / 2);
        if (need && PM.consec >= limit) {
            raise_fault(PM_FAULT_EMPTY, "No screws are coming out. Refill the magazine or clear the jam, then press Resume");
            return;
        }
        PM.state = need ? PM_RUNNING : PM_FLUSHING;
        PM.phaseT = now; PM.moveLimitMs = 0;
        if (need) {
            move_drum_slot(1);
            PM.steps++;
            if (c->fast && !c->dropSensor) { move_strip_slot(1); PM.phase = PH_BOTH_WAIT; }
            else PM.phase = PH_DRUM_WAIT;
        } else {
            move_strip_slot(1);
            PM.phase = PH_STRIP_WAIT;
        }
        return;
    }
    case PH_DRUM_WAIT:
        if (PM.hal->stepper_busy(PM_AXIS_DRUM)) break;
        if (c->dropSensor) { PM.phase = PH_DROP_WAIT; PM.phaseT = now; return; }
        PM.pk[0] |= PK_EXPECT;
        PM.moveLimitMs = 0; PM.phaseT = now;
        move_strip_slot(1); PM.phase = PH_STRIP_WAIT;
        return;
    case PH_DROP_WAIT:
        if (now - PM.phaseT < (uint32_t)c->dropWaitMs) return;
        if (PM.hal->ir_take(PM_IR_DROP) > 0) {
            PM.pk[0] |= PK_EXPECT; PM.consec = 0; PM.primed = true;
            PM.moveLimitMs = 0; PM.phaseT = now;
            move_strip_slot(1); PM.phase = PH_STRIP_WAIT;
        } else {
            PM.miss++; PM.consec++;
            pm_event(1, "Empty groove at the drum, turning one more");
            PM.phase = PH_DECIDE;
        }
        return;
    case PH_BOTH_WAIT:
        if (PM.hal->stepper_busy(PM_AXIS_DRUM) || PM.hal->stepper_busy(PM_AXIS_STRIP)) break;
        after_strip_move();
        PM.pk[0] |= PK_EXPECT;                       // it fell into the pocket that just arrived
        PM.phase = PH_DECIDE;
        return;
    case PH_STRIP_WAIT:
        if (PM.hal->stepper_busy(PM_AXIS_STRIP)) break;
        after_strip_move();
        PM.phase = PH_DECIDE;
        return;
    }
    if (PM.moveLimitMs && now - PM.phaseT > PM.moveLimitMs) {
        PM.phase = PH_DECIDE;
        raise_fault(PM_FAULT_MOTOR, "A motor did not finish its move. Check the wiring and the 5 V supply, then press Resume");
    }
}

static void try_start_next(void) {
    if (PM.qlen == 0) { PM.wait = PM_WAIT_NONE; PM.startReq = false; return; }
    const pm_order_t *o = &PM.queue[0];
    if (!PM.cfg.autostart && !PM.startReq) { PM.wait = PM_WAIT_START; return; }
    if (strcmp(o->sku, PM.loaded) != 0) { PM.wait = PM_WAIT_CHANGEOVER; return; }
    const pm_sku_t *s = sku_find(o->sku);
    if (s && s->stock < o->qty) { PM.wait = PM_WAIT_STOCK; return; }
    int bay = o->bay;
    if (bay >= PM.cfg.bayCount) bay = -1;               // queued for a bay that has been switched off since
    if (bay >= 0) { if (PM.bays[bay].state != PM_BAY_FREE) bay = -2; }
    else for (int i = 0; i < PM.cfg.bayCount; i++) if (PM.bays[i].state == PM_BAY_FREE) { bay = i; break; }
    if (bay < 0) { PM.wait = PM_WAIT_BAYS; return; }

    PM.job = *o;
    memmove(&PM.queue[0], &PM.queue[1], sizeof(pm_order_t) * (size_t)(PM.qlen - 1));
    PM.qlen--;
    PM.wait = PM_WAIT_NONE;
    PM.active = true; PM.abortReq = false; PM.pauseReq = false;
    PM.steps = PM.ir1 = PM.ir2 = PM.miss = PM.stray = PM.consec = 0;
    memset(PM.pk, 0, sizeof PM.pk);
    PM.hal->ir_take(PM_IR_DROP); PM.hal->ir_take(PM_IR_1); PM.hal->ir_take(PM_IR_2);   // forget anything seen while idle
    PM.bay = bay;
    pm_bay_t *b = &PM.bays[bay];
    b->state = PM_BAY_FILLING; b->orderId = PM.job.id; b->qty = 0; b->result = PM_RES_OK;
    copy(b->sku, PM.job.sku, sizeof b->sku);
    PM.jobStart = PM.phaseT = PM.hal->millis();
    servo_to(bay_angle(bay));
    PM.state = PM_MOVING; PM.phase = PH_DECIDE;
    pm_event(0, "Order #%u started: %ld x %s into %s", (unsigned)PM.job.id, (long)PM.job.qty, PM.job.sku, bay_name(bay));
    PM.dirty = true;
}

void pm_tick(void) {
    uint32_t now = PM.hal->millis();
    beep_tick(now);
    switch (PM.state) {
    case PM_IDLE:     try_start_next(); break;
    case PM_MOVING:   if (now - PM.phaseT >= (uint32_t)PM.cfg.settleMs) { PM.state = PM_RUNNING; PM.phase = PH_DECIDE; } break;
    case PM_RUNNING:
    case PM_FLUSHING: run_cycle(now); break;
    case PM_PAUSED:
    case PM_FAULT:    break;
    }
    // status light: steady while working, fast blink on a fault, short blink every 2 s when idle
    bool led = PM.state == PM_FAULT ? (now / 150) % 2 == 0 : PM.active ? true : (now % 2000) < 60;
    PM.hal->led(led);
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
        if (PM.qlen == 0 && !PM.active) return "The queue is empty";
        PM.startReq = true; return NULL;
    }
    if (strcmp(action, "pause") == 0) {
        if (!PM.active || PM.state == PM_PAUSED || PM.state == PM_FAULT) return "Nothing is running";
        PM.pauseReq = true; return NULL;
    }
    if (strcmp(action, "resume") == 0) {
        if (PM.state == PM_PAUSED) { PM.state = PM.resumeTo == PM_FLUSHING ? PM_FLUSHING : PM_RUNNING; PM.phase = PH_DECIDE; pm_event(0, "Resumed"); return NULL; }
        if (PM.state == PM_FAULT) {
            if (PM.fault == PM_FAULT_EMPTY)          // what is on the strip was dropped from an empty magazine: do not count it against the refill
                for (int i = 0; i < PM_MAX_POCKETS; i++) if ((PM.pk[i] & PK_EXPECT) && !(PM.pk[i] & PK_SEEN1)) PM.pk[i] |= PK_DOUBT;
            PM.fault = PM_FAULT_NONE; PM.consec = 0; beep_stop();
            PM.state = PM_RUNNING; PM.phase = PH_DECIDE; pm_event(0, "Resumed after a stop");
            return NULL;
        }
        if (PM.pauseReq) { PM.pauseReq = false; return NULL; }
        return "The machine is not paused";
    }
    if (strcmp(action, "abort") == 0) {
        if (!PM.active) return "Nothing is running";
        PM.abortReq = true; PM.pauseReq = false; beep_stop();
        if (PM.state == PM_PAUSED || PM.state == PM_FAULT) { PM.fault = PM_FAULT_NONE; PM.state = PM_FLUSHING; PM.phase = PH_DECIDE; }
        return NULL;
    }
    if (strcmp(action, "ack") == 0 || strcmp(action, "mute") == 0) { beep_stop(); return NULL; }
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
    int32_t after = is_delta ? s->stock + value : value;
    if (after < 0 || after > 1000000) return "Stock must be between 0 and 1,000,000";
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
    if (strcmp(PM.loaded, id) == 0) return "That screw is in the magazine. Load another one first";
    if (PM.active && strcmp(PM.job.sku, id) == 0) return "That screw is being picked right now";
    for (int i = 0; i < PM.qlen; i++) if (strcmp(PM.queue[i].sku, id) == 0) return "There are waiting orders for that screw";
    memset(s, 0, sizeof *s);
    PM.dirty = true;
    return NULL;
}

const char *pm_jog(const char *axis, int32_t n) {
    if (!axis) return "Missing axis";
    bool idle = !PM.active;
    bool held = PM.state == PM_PAUSED || PM.state == PM_FAULT;
    if (strcmp(axis, "buzzer") == 0) { beep(2, 100, 100, false); return PM.cfg.buzzer ? NULL : "The buzzer is switched off in the settings"; }
    if (PM.hal->stepper_busy(PM_AXIS_DRUM) || PM.hal->stepper_busy(PM_AXIS_STRIP)) return "A motor is still moving";
    if (strcmp(axis, "drum") == 0 || strcmp(axis, "drumfine") == 0) {
        if (!idle && !held) return "Pause the machine first";
        if (n == 0 || n > 4096 || n < -4096) return "Step count must be between 1 and 4096";
        if (axis[4]) { PM.hal->stepper_move(PM_AXIS_DRUM, n * PM.cfg.drumDir, step_us(PM.cfg.drumRpm10, PM.cfg.drumSteps)); return NULL; }
        if (n > 12 || n < -12) return "Move at most 12 grooves at a time";
        int32_t total = 0;
        for (int i = 0; i < (n < 0 ? -n : n); i++) total += slot_steps(&PM.drumAcc, PM.cfg.drumSteps, PM.cfg.grooves);
        PM.hal->stepper_move(PM_AXIS_DRUM, (n < 0 ? -total : total) * PM.cfg.drumDir, step_us(PM.cfg.drumRpm10, PM.cfg.drumSteps));
        PM.drumSlots += (uint32_t)n;
        return NULL;
    }
    if (strcmp(axis, "strip") == 0 || strcmp(axis, "stripfine") == 0) {
        if (!idle) return "Jog the strip only when no order is running";
        if (n == 0 || n > 4096 || n < -4096) return "Step count must be between 1 and 4096";
        if (axis[5]) { PM.hal->stepper_move(PM_AXIS_STRIP, n * PM.cfg.stripDir, step_us(PM.cfg.stripRpm10, PM.cfg.stripSteps)); return NULL; }
        if (n > 48 || n < -48) return "Move at most 48 pockets at a time";
        int32_t total = 0;
        for (int i = 0; i < (n < 0 ? -n : n); i++) total += slot_steps(&PM.stripAcc, PM.cfg.stripSteps, PM.cfg.teeth);
        PM.hal->stepper_move(PM_AXIS_STRIP, (n < 0 ? -total : total) * PM.cfg.stripDir, step_us(PM.cfg.stripRpm10, PM.cfg.stripSteps));
        PM.cycle += (uint32_t)n;
        return NULL;
    }
    if (strcmp(axis, "servo") == 0) {            // n is a bay, 0 to 3
        if (!idle) return "Move the box only when no order is running";
        if (n < 0 || n >= PM.cfg.bayCount) return "That bay is switched off in the settings";
        servo_to(bay_angle((int)n)); return NULL;
    }
    if (strcmp(axis, "servodeg") == 0) {
        if (!idle) return "Move the box only when no order is running";
        if (n < 0 || n > 180) return "Angle must be 0 to 180";
        servo_to((int)n); return NULL;
    }
    return "Unknown axis";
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
    bool ok = saved && saved->magic == PM_PERSIST_MAGIC && saved->size == sizeof(pm_persist_t) && config_check(&saved->cfg) == NULL;
    if (ok) {
        PM.cfg = saved->cfg;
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
        seed_sku(0, "M4x10", "M4 \xC3\x97 10 mm", 20, 5);
        seed_sku(1, "M4x25", "M4 \xC3\x97 25 mm", 15, 5);
        copy(PM.loaded, "M4x10", sizeof PM.loaded);
        PM.nextOrderId = 1;
    }
    PM.histN = PM.totalOrders;
    PM.cfgN = 1;
    PM.state = PM_IDLE;
    copy(PM.netMode, "none", sizeof PM.netMode);
    servo_to(bay_angle(0));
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
