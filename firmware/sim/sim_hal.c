#include "sim_hal.h"
#include <stdlib.h>
#include <string.h>

sim_t SIM;

static struct {
    uint64_t us;                                   // virtual clock
    struct { bool busy; int32_t steps; uint64_t start, end; } ax[3];
    int64_t  pos[3];                               // total steps taken by each motor
    int64_t  slot[3];                              // grooves / pockets already accounted for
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

static void pulse(int ch) {                        // the output changes twice: there and back
    V.ir[ch] += 2;
    if (!SIM.quick) { V.lvl[ch] = true; V.lvlUntil[ch] = V.us + 120000; }
}

static void land_in_bay(void) {
    for (int i = 0; i < PM_BAYS; i++)
        if (abs(SIM.servo - SIM.bayAngle[i]) <= 4) { SIM.box[i]++; return; }
    SIM.lost++;
}

void sim_prime(void) { /* v6 exits do not use prototype pocket priming */ }

static void finish_move(int axis) {
    V.ax[axis].busy = false;
    V.pos[axis] += V.ax[axis].steps;
    if (axis == PM_AXIS_BELT) {
        // Physical travel requirement is independent of configured clearance time.
        if (llabs(V.pos[axis]) >= 4096) {
            while (SIM.in_transit > 0) { land_in_bay(); SIM.in_transit--; }
            V.pos[axis] = 0;
        }
        return;
    }
    int64_t reached = llabs(V.pos[axis]) / 128;
    while (V.slot[axis] < reached) {
        V.slot[axis]++;
        int *inventory = axis == PM_AXIS_DRUM ? &SIM.tray : &SIM.magazine_b;
        if (*inventory <= 0 || rnd() < SIM.missRate) continue;
        (*inventory)--; SIM.drops++; SIM.in_transit++;
        double blind = axis == PM_AXIS_DRUM ? SIM.ir1Blind : SIM.ir2Blind;
        int header = pm_sensor_of(axis);                  // the sensor at this exit is plugged into the header the settings name
        if (header >= 0 && rnd() >= blind) pulse(header);
    }
}

void sim_advance(uint32_t ms) {
    uint64_t target = V.us + (uint64_t)ms * 1000;
    for (;;) {
        int next = -1;
        for (int a = 0; a < 3; a++)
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
    if (axis < 0 || axis >= 3) return;
    if (steps == 0) { V.ax[axis].busy = false; return; }
    V.ax[axis].busy = true; V.ax[axis].steps = steps;
    V.ax[axis].start = V.us; V.ax[axis].end = V.us + (uint64_t)(steps < 0 ? -steps : steps) * step_us;
}
static bool     h_busy(int axis) { return V.ax[axis].busy; }
static void     h_servo(int deg) { SIM.servo = deg; }
static uint32_t h_take(int ch) { uint32_t n = V.ir[ch]; V.ir[ch] = 0; return n; }
static bool     h_level(int ch) { return V.lvl[ch] != SIM.flip; }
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
    SIM.tray = 150; SIM.magazine_b = 150;
    SIM.d1 = 12; SIM.d2 = 15; SIM.dEnd = 19;
    SIM.drumSteps = 4096; SIM.grooves = 6; SIM.stripSteps = 4096; SIM.teeth = 6;
    SIM.bayAngle[0] = 20; SIM.bayAngle[1] = 65; SIM.bayAngle[2] = 110; SIM.bayAngle[3] = 155;
}
