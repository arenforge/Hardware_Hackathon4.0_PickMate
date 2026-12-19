// PickMate core: everything the machine decides, with no ESP32 code in it.
// The same file runs on the Glyph S3 Lucid (firmware/main) and on a laptop (firmware/sim),
// so the logic can be tested before the board is wired.
//
// The machine:  magazine -> 6-groove drum (stepper) -> link strip (stepper) -> IR 1 -> IR 2
//               -> end of strip -> rotating box with 4 bays (servo) ; buzzer for alarms.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PM_FW_VERSION   "0.6.7-candidate"
#define PM_BAYS         4
#define PM_MAX_SKUS     8
#define PM_MAX_QUEUE    8
#define PM_HIST         32
#define PM_EVENTS       32
#define PM_MOVES        16
#define PM_MAX_POCKETS  48
#define PM_ID_LEN       16
#define PM_NAME_LEN     32
#define PM_NOTE_LEN     24

// ---------------------------------------------------------------- hardware layer
// The core never touches a pin. It calls these, and each platform fills them in.
enum { PM_AXIS_DRUM = 0, PM_AXIS_STRIP = 1, PM_AXIS_BELT = 2, PM_AXIS_COUNT = 3 };
enum { PM_IR_DROP = 0, PM_IR_1 = 1, PM_IR_2 = 2 };   // the three sensor headers: PM_IR_1 is IR1 (J5), PM_IR_2 is IR2 (J6), PM_IR_DROP is IR3 (J7)

typedef struct {
    void     (*stepper_move)(int axis, int32_t steps, uint32_t step_us); // start a move and return at once
    bool     (*stepper_busy)(int axis);
    void     (*servo_write)(int deg);
    uint32_t (*ir_take)(int ch);        // changes of the sensor output (either way) since the last call, then reset to 0
    bool     (*ir_level)(int ch);       // is something in front of the sensor right now
    void     (*buzzer)(bool on);
    void     (*led)(bool on);
    uint32_t (*millis)(void);
} pm_hal_t;

// ---------------------------------------------------------------- settings
// Every setting is a whole number so the web app can read and write them by name.
typedef struct {
    int32_t drumSteps;    // half-steps for one turn of the drum (28BYJ-48: 4096)
    int32_t stripSteps;   // half-steps for one turn of the strip sprocket
    int32_t grooves;      // grooves on the drum (6): one screw per groove
    int32_t teeth;        // sprocket teeth (6): one pocket per tooth
    int32_t drumRpm10;    // drum speed, rpm x 10
    int32_t stripRpm10;   // strip speed, rpm x 10
    int32_t drumDir;      // 1 or -1
    int32_t stripDir;     // 1 or -1
    int32_t sensorA;      // sensor header magazine A counts with: 1, 2 or 3; 0 is its own, IR1; 4 is no sensor, count by the dropper's turns (the first prototype kept "fast" here)
    int32_t d1;           // pockets from the drop point to IR 1
    int32_t d2;           // pockets from the drop point to IR 2
    int32_t dEnd;         // pockets from the drop point to the end of the strip
    int32_t irLow;        // 1: sensor output is LOW when it sees a screw
    int32_t sensorB;      // sensor header magazine B counts with: 1, 2 or 3; 0 is its own, IR2 (was "dropSensor")
    int32_t dropWaitMs;   // how long to wait for that sensor after a drum step
    int32_t jamShakes;    // back-and-forward shakes in one try to free a stuck screw (the first prototype kept "verify" here; same place, so saved data still fits)
    int32_t retry;        // empty grooves in a row before the machine stops and asks for help
    int32_t settleMs;     // time for the servo to reach a bay
    int32_t bayCount;     // boxes the machine can fill: 1 (a single box, no turning) up to 4 bays on the servo
    int32_t bay0, bay1, bay2, bay3; // servo angle of each bay
    int32_t servoMinUs;   // pulse width at 0 degrees
    int32_t servoMaxUs;   // pulse width at 180 degrees
    int32_t buzzer;       // 0: silent
    int32_t autostart;    // 1: a new order starts by itself when the machine is free
    int32_t cfgRev;       // which one-time setting changes this saved data has had (the first prototype kept "hold" here)
    int32_t beltSteps, beltRpm10, beltDir;
    int32_t transportAMs, transportBMs;
    int32_t noFlowMs;
    int32_t lastTurn;     // without a sensor: half-steps the dropper keeps turning after the last count, so that screw drops (was "quietMs")
    int32_t magazineA, magazineB; // SKU index + 1, zero means unassigned
    int32_t irBLow;
    int32_t jamBackSteps, jamForwardSteps, jamRpm10, jamSettleMs;
    int32_t sensorActiveMs, sensorClearMs;
} pm_config_t;

// ---------------------------------------------------------------- data
typedef struct {
    char    id[PM_ID_LEN];
    char    name[PM_NAME_LEN];
    int32_t stock;        // pieces left in the magazine and its refill box
    int32_t reorder;      // warn when stock falls to this
    int32_t picked;       // pieces picked since the counter was reset
    uint8_t used;
} pm_sku_t;

typedef struct {
    uint16_t id;
    char     sku[PM_ID_LEN];
    int32_t  qty;
    int8_t   bay;         // -1: next free bay
    char     note[PM_NOTE_LEN];
} pm_order_t;

typedef enum { PM_RES_OK = 0, PM_RES_MISMATCH, PM_RES_OVER, PM_RES_SHORT, PM_RES_ABORTED, PM_RES_UNVERIFIED } pm_result_t;

typedef struct {
    uint16_t id;
    char     sku[PM_ID_LEN];
    char     note[PM_NOTE_LEN];
    int32_t  qty, ir1, ir2, miss;
    int8_t   bay;
    uint8_t  result;      // pm_result_t
    uint32_t seconds;     // how long the order took
    uint32_t epoch;       // finish time (0 if the clock was never set)
} pm_hist_t;

typedef enum { PM_BAY_FREE = 0, PM_BAY_FILLING, PM_BAY_READY } pm_bay_state_t;
typedef struct { uint8_t state; uint16_t orderId; char sku[PM_ID_LEN]; int32_t qty; uint8_t result; } pm_bay_t;

typedef struct { uint32_t epoch; char sku[PM_ID_LEN]; int32_t delta; int32_t after; char reason[PM_NOTE_LEN]; } pm_move_t;

typedef enum { PM_IDLE = 0, PM_MOVING, PM_RUNNING, PM_FLUSHING, PM_PAUSED, PM_FAULT } pm_state_t;
typedef enum { PM_FAULT_NONE = 0, PM_FAULT_EMPTY, PM_FAULT_MOTOR } pm_fault_t;
typedef enum { PM_WAIT_NONE = 0, PM_WAIT_START, PM_WAIT_CHANGEOVER, PM_WAIT_BAYS, PM_WAIT_STOCK } pm_wait_t;

// What is saved to flash. Plain data, no pointers.
#define PM_PERSIST_MAGIC 0x504D3034u   // PM03: independent belt and magazines
typedef struct {
    uint32_t    magic;
    uint32_t    size;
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
} pm_persist_t;

// ---------------------------------------------------------------- lifecycle
void pm_init(const pm_hal_t *hal, const pm_persist_t *saved /* NULL: factory defaults */, bool simulated);
void pm_tick(void);                       // call every 5 ms or so
bool pm_dirty(void);                      // something changed that should be saved
void pm_export(pm_persist_t *out);        // copy of what to save; clears the dirty flag
void pm_set_net(const char *mode, const char *ip, const char *ssid, const char *sta, const char *staIp);
void pm_config_defaults(pm_config_t *c);

// ---------------------------------------------------------------- commands (also reachable through pm_api)
const char *pm_order_add(const char *sku, int32_t qty, int bay, const char *note, uint16_t *id_out); // NULL on success, else why not
const char *pm_order_cancel(uint16_t id);
const char *pm_control(const char *action);       // start | pause | resume | abort | ack | mute
const char *pm_bay_clear(int bay);                // -1: all bays
const char *pm_load(const char *sku);             // which screw is in the magazine now
const char *pm_stock(const char *sku, int32_t value, bool is_delta, const char *reason);
const char *pm_jog(const char *axis, int32_t n);  // m1 | m2 | m3 (n half-steps), m1run | m2run | m3run (n: 1 forward, -1 back, 0 stop), servodeg
void        pm_set_epoch(uint32_t epoch);
const char *pm_config_set(const char *json);      // applies every known setting found in a flat JSON object, e.g. {"fast":1}
const char *pm_sku_upsert(const char *id, const char *name, int32_t stock, bool has_stock, int32_t reorder, bool has_reorder);
const char *pm_sku_delete(const char *id);

// ---------------------------------------------------------------- read-only view for tests and the platform layer
typedef struct {
    pm_state_t state; pm_fault_t fault; pm_wait_t wait;
    bool active; uint16_t orderId; int32_t target, dropped, ir1, ir2, miss, stray; int bay;
    uint32_t cycle; int queueLen;
    int recovery, attempt;
    uint32_t belt_tail_ms;
    int dropper; // 0=A, 1=B, -1=no current source
} pm_status_t;
void pm_status(pm_status_t *out);
const pm_config_t *pm_config(void);
bool               pm_eye(int dropper);                  // does that magazine's sensor see something right now (relative to its learned resting reading)
int                pm_sensor_of(int dropper);            // PM_IR_1, PM_IR_2 or PM_IR_DROP: the sensor header that magazine counts with. -1: it runs without a sensor
const pm_sku_t    *pm_sku_find(const char *id);
const pm_bay_t    *pm_bay(int bay);                       // NULL if there is no such bay
const char        *pm_loaded(void);                       // code of the screw in the magazine, "" if none
const pm_hist_t   *pm_hist_at(int newest_first_index);   // NULL past the end
int                pm_hist_count(void);

// ---------------------------------------------------------------- HTTP API, shared by the ESP32 and the simulator
typedef struct { char *p; size_t cap, len; bool overflow; } pm_buf_t;
// Returns the HTTP status. `out` receives JSON (or CSV for /api/history.csv; *ctype tells which).
int pm_api(const char *method, const char *path, const char *query, const char *body, pm_buf_t *out, const char **ctype);

// small JSON helpers (pm_json.c)
void pm_buf_init(pm_buf_t *b, char *mem, size_t cap);
void pm_buf_printf(pm_buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void pm_buf_json_str(pm_buf_t *b, const char *s);         // adds "s" with escaping
bool pm_json_str(const char *body, const char *key, char *out, size_t n);
bool pm_json_int(const char *body, const char *key, int32_t *out);

#ifdef __cplusplus
}
#endif
