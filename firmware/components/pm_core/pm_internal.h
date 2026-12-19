// Shared between pm_core.c (the machine) and pm_api.c (the HTTP API). Not for platform code.
#pragma once
#include "pm_core.h"

// pocket flags
#define PK_EXPECT 0x01   // the drum was stepped over this pocket, a screw should be in it
#define PK_SEEN1  0x02   // IR 1 saw it
#define PK_SEEN2  0x04   // IR 2 saw it
#define PK_MISSED 0x08   // it reached IR 1 and nothing was there
#define PK_STRAY  0x10   // IR 1 saw a screw nobody asked for
#define PK_DOUBT  0x20   // dropped just before the tray ran empty, so probably not there

enum { PH_DECIDE = 0, PH_DRUM_WAIT, PH_DROP_WAIT, PH_STRIP_WAIT, PH_BOTH_WAIT };

typedef struct { uint32_t seq, ms; uint8_t level; char text[72]; } pm_event_t;   // level 0 info, 1 warning, 2 error

typedef struct {
    const pm_hal_t *hal;
    bool        sim;
    int         dropper;
    uint32_t    flow_at, quiet_at, transport_at;
    bool sensor_raw[2], sensor_armed[2];
    uint32_t sensor_since[2];
    int recovery_phase, recovery_attempt;
    uint32_t recovery_at;
    int recovery_left;                  // shakes still to do in this try
    uint8_t feeding; uint32_t feed_at;  // by hand during an order: 1 the dropper is kept turning, 2 it was stopped, 0 neither
    int32_t turn_steps;                 // without a sensor: dropper half-steps already turned into counted screws
    bool rest[2], rest_known[2];        // each magazine sensor's resting reading, learned while idle
    bool rest_seen[2]; uint32_t rest_since[2];
    uint32_t flips[2], pulse_at[2];     // output changes not yet turned into a count, and when the last screw was counted
    uint32_t pulses[2];                 // screws each magazine's sensor has seen since power-up, order or not
    int32_t recovery_from;              // the count when this try began: a higher count means the screw came free
    int8_t  run_dir[PM_AXIS_COUNT];     // bench test: 1 or -1 while a motor is kept turning, 0 otherwise
    uint32_t run_at[PM_AXIS_COUNT];     // when that started, so a forgotten test stops by itself

    // saved data
    pm_config_t cfg;
    pm_sku_t    skus[PM_MAX_SKUS];
    pm_hist_t   hist[PM_HIST];
    uint16_t    histHead, histCount;
    pm_move_t   moves[PM_MOVES];
    uint16_t    moveHead, moveCount;
    pm_bay_t    bays[PM_BAYS];
    char        loaded[PM_ID_LEN];
    uint16_t    nextOrderId;
    uint32_t    totalOrders, totalPieces;

    // waiting orders
    pm_order_t  queue[PM_MAX_QUEUE];
    int         qlen;

    // machine
    pm_state_t  state, resumeTo;
    pm_fault_t  fault;
    pm_wait_t   wait;
    bool        active, abortReq, pauseReq, startReq;
    bool        primed;                 // the drum has delivered a screw since it was last loaded
    pm_order_t  job;
    int32_t     steps, ir1, ir2, miss, stray, consec;
    int         bay, phase, servoDeg;
    uint32_t    phaseT, moveLimitMs, jobStart, cycle, drumSlots;
    uint8_t     pk[PM_MAX_POCKETS];
    int32_t     drumAcc, stripAcc;

    // buzzer and LED
    int         bzLeft; uint32_t bzOn, bzOff, bzT; bool bzState, bzRepeat;

    // log, clock, bookkeeping
    pm_event_t  ev[PM_EVENTS];
    uint32_t    evSeq;
    uint32_t    epochBase, epochAtMs;
    bool        dirty;
    uint32_t    cfgN, histN, lastIrMs[3];
    char        netMode[12], netIp[20], netSsid[33], netSta[14], netStaIp[20];
} pm_s_t;

extern pm_s_t PM;

typedef struct { const char *key; size_t off; int32_t min, max, def; } pm_cfgkey_t;
extern const pm_cfgkey_t PM_CFG_KEYS[];
extern const int PM_CFG_NKEYS;

void        pm_event(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
uint32_t    pm_epoch(void);
const char *pm_result_name(int r);
const char *pm_state_name(pm_state_t s);
bool        pm_eye(int dropper);                 // does that magazine's sensor see something right now
