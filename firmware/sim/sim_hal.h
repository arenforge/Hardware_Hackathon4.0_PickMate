// A pretend PickMate machine for the laptop: two steppers, a strip with real screws in its
// pockets, three IR sensors, a servo and four bays. Time is virtual, so tests run instantly.
#pragma once
#include "pm_core.h"

typedef struct {
    // knobs
    int    tray;            // screws in magazine A
    int    magazine_b;      // screws physically in magazine B
    int    in_transit;      // pieces on the belt, independent of core counters
    bool   flip;            // every sensor reads the other way round, as with a wrongly set or a different module
    bool   quick;           // screws cross the beam between two looks: only the count of output changes shows them
    double missRate;        // chance that a groove comes round empty
    double ir1Blind;        // chance that IR 1 fails to see a screw
    double ir2Blind;        // chance that IR 2 fails to see a screw
    int    d1, d2, dEnd;    // where the sensors and the strip end really are (pockets from the drop point)
    int    drumSteps, grooves, stripSteps, teeth;
    int    bayAngle[PM_BAYS];
    // what happened
    int    box[PM_BAYS];    // screws that really fell into each bay
    int    lost;            // screws that fell while the servo was between bays
    int    beeps;           // times the buzzer switched on
    bool   buzzer, led;
    int    servo;
    int    drops;           // screws that really fell out of the drum
    bool   pocket[64];      // screws really lying on the strip
} sim_t;

extern sim_t SIM;
extern const pm_hal_t SIM_HAL;

void     sim_reset(unsigned seed);
void     sim_prime(void);               // fill the grooves that are on their way down
void     sim_advance(uint32_t ms);      // move virtual time forward and finish any motor moves that are due
uint32_t sim_now(void);

// sim_api.c: the real API plus /api/sim (knobs for the pretend machine) and a stand-in /api/wifi
extern int SIM_SPEED;                   // how many times faster than real time the pretend machine runs
int      sim_api(const char *method, const char *path, const char *query, const char *body, pm_buf_t *out, const char **ctype);
void     sim_sync_tray(void);           // put as many screws in the pretend tray as the stock list says
