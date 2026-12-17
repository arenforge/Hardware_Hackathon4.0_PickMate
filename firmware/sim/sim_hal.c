#include "sim_hal.h"
#include <stdlib.h>
#include <string.h>

sim_t SIM;

static struct {
    uint64_t us;                                   // virtual clock
    struct { bool busy; int32_t steps; uint64_t start, end; } ax[2];
    int64_t  pos[2];                               // total steps taken by each motor
    int64_t  slot[2];                              // grooves / pockets already accounted for
    uint32_t ir[3];
    bool     lvl[3];
    uint64_t lvlUntil[3];
    bool     groove[24];
    int      top;
    bool     dropPending;                          // a screw left the drum while the strip was already most of the way
    unsigned seed;
} V;

static double rnd(void) {                          // small repeatable generator, so a failing test fails every time
    V.seed = V.seed * 1664525u + 1013904223u;
    return (double)(V.seed >> 8) / 16777216.0;
}

static void pulse(int ch) { V.ir[ch]++; V.lvl[ch] = true; V.lvlUntil[ch] = V.us + 120000; }

static void land_in_bay(void) {
    for (int i = 0; i < PM_BAYS; i++)
        if (abs(SIM.servo - SIM.bayAngle[i]) <= 4) { SIM.box[i]++; return; }
    SIM.lost++;
}

// The drum fills a groove at the top and empties it at the bottom, half a turn later.
// So after a fresh start the first few grooves come round empty, exactly like the real one.
static void drum_slot(void) {
    int g = SIM.grooves;
    V.top = (V.top + 1) % g;
    if (SIM.tray > 0 && rnd() >= SIM.missRate) { V.groove[V.top] = true; SIM.tray--; }
    int bottom = (V.top + g - g / 2) % g;
    if (!V.groove[bottom]) return;
    V.groove[bottom] = false;
    SIM.drops++;
    pulse(PM_IR_DROP);
    bool late = V.ax[PM_AXIS_STRIP].busy &&
                (V.us - V.ax[PM_AXIS_STRIP].start) * 2 >= (V.ax[PM_AXIS_STRIP].end - V.ax[PM_AXIS_STRIP].start);
    if (late) V.dropPending = true;                // it lands in the pocket that is arriving
    else SIM.pocket[0] = true;
}

void sim_prime(void) {                             // as if the drum had already been running: grooves on the way down are full
    int g = SIM.grooves;
    for (int k = 0; k < g / 2 && SIM.tray > 0; k++) { V.groove[(V.top + g - k) % g] = true; SIM.tray--; }
}

static void strip_slot(void) {                     // the strip moved one pocket
    if (SIM.pocket[SIM.dEnd]) land_in_bay();
    memmove(&SIM.pocket[1], &SIM.pocket[0], sizeof SIM.pocket - sizeof SIM.pocket[0]);
    SIM.pocket[0] = false;
    for (int i = SIM.dEnd + 1; i < 64; i++) SIM.pocket[i] = false;
    if (SIM.pocket[SIM.d1] && rnd() >= SIM.ir1Blind) pulse(PM_IR_1);
    if (SIM.pocket[SIM.d2] && rnd() >= SIM.ir2Blind) pulse(PM_IR_2);
}

static void finish_move(int axis) {
    V.ax[axis].busy = false;
    V.pos[axis] += V.ax[axis].steps;
    int64_t per_rev = axis == PM_AXIS_DRUM ? SIM.drumSteps : SIM.stripSteps;
    int64_t slots = axis == PM_AXIS_DRUM ? SIM.grooves : SIM.teeth;
    int64_t reached = (V.pos[axis] * slots + per_rev / 2) / per_rev;   // nearest whole groove / pocket
    while (V.slot[axis] < reached) {
        V.slot[axis]++;
        if (axis == PM_AXIS_DRUM) drum_slot();
        else { strip_slot(); if (V.dropPending) { V.dropPending = false; SIM.pocket[0] = true; } }
    }
    if (V.slot[axis] > reached) V.slot[axis] = reached;                // jogged backwards: nothing drops
}

void sim_advance(uint32_t ms) {
    uint64_t target = V.us + (uint64_t)ms * 1000;
    for (;;) {
        int next = -1;
        for (int a = 0; a < 2; a++)
            if (V.ax[a].busy && V.ax[a].end <= target && (next < 0 || V.ax[a].end < V.ax[next].end)) next = a;
        if (next < 0) break;
        V.us = V.ax[next].end;
        finish_move(next);
    }
    V.us = target;
    for (int c = 0; c < 3; c++) if (V.lvl[c] && V.us >= V.lvlUntil[c]) V.lvl[c] = false;
}

uint32_t sim_now(void) { return (uint32_t)(V.us / 1000); }

// ---- the functions the core calls
static void h_move(int axis, int32_t steps, uint32_t step_us) {
    if (steps == 0) return;
    V.ax[axis].busy = true; V.ax[axis].steps = steps;
    V.ax[axis].start = V.us; V.ax[axis].end = V.us + (uint64_t)(steps < 0 ? -steps : steps) * step_us;
}
static bool     h_busy(int axis) { return V.ax[axis].busy; }
static void     h_servo(int deg) { SIM.servo = deg; }
static uint32_t h_take(int ch) { uint32_t n = V.ir[ch]; V.ir[ch] = 0; return n; }
static bool     h_level(int ch) { return V.lvl[ch]; }
static void     h_buzzer(bool on) { if (on && !SIM.buzzer) SIM.beeps++; SIM.buzzer = on; }
static void     h_led(bool on) { SIM.led = on; }
static uint32_t h_millis(void) { return sim_now(); }

const pm_hal_t SIM_HAL = { h_move, h_busy, h_servo, h_take, h_level, h_buzzer, h_led, h_millis };

void sim_reset(unsigned seed) {
    memset(&SIM, 0, sizeof SIM);
    memset(&V, 0, sizeof V);
    V.seed = (seed ? seed : 1) * 2654435761u;      // spread small seeds out
    for (int i = 0; i < 8; i++) rnd();
    V.us = 1000000;                                // start at 1 s so "0" can mean "never"
    SIM.tray = 150;
    SIM.d1 = 12; SIM.d2 = 15; SIM.dEnd = 19;
    SIM.drumSteps = 4096; SIM.grooves = 6; SIM.stripSteps = 4096; SIM.teeth = 6;
    SIM.bayAngle[0] = 20; SIM.bayAngle[1] = 65; SIM.bayAngle[2] = 110; SIM.bayAngle[3] = 155;
}
