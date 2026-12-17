// The same core and pretend machine, built as WebAssembly so the web app can run a full
// demo inside the browser with no board and no server.   make wasm
// webapp/js/sim.js loads the result and answers the app's API calls from it.
#include "pm_core.h"
#include "sim_hal.h"
#include <string.h>

#define EXPORT(name) __attribute__((export_name(#name)))

static char in_mem[4][2048];            // method, path, query, body: written by JavaScript
static char out_mem[32768];
static pm_buf_t out;
static const char *out_type = "application/json";
static pm_persist_t store;

EXPORT(pm_w_in)       char    *pm_w_in(int i) { return in_mem[i & 3]; }
EXPORT(pm_w_in_size)  int      pm_w_in_size(void) { return (int)sizeof in_mem[0]; }
EXPORT(pm_w_out)      char    *pm_w_out(void) { return out_mem; }
EXPORT(pm_w_out_len)  int      pm_w_out_len(void) { return (int)out.len; }
EXPORT(pm_w_out_csv)  int      pm_w_out_csv(void) { return strncmp(out_type, "text/csv", 8) == 0; }
EXPORT(pm_w_store)    void    *pm_w_store(void) { return &store; }
EXPORT(pm_w_store_size) int    pm_w_store_size(void) { return (int)sizeof store; }

// have_saved: JavaScript has copied an earlier pm_w_store block back in.
EXPORT(pm_w_init) void pm_w_init(unsigned seed, int have_saved, unsigned epoch) {
    sim_reset(seed);
    pm_init(&SIM_HAL, have_saved ? &store : NULL, true);
    if (epoch) pm_set_epoch(epoch);
    pm_set_net("demo", "", "in your browser", "", "");
    sim_sync_tray();
    sim_prime();
}

EXPORT(pm_w_tick) void pm_w_tick(int ms) {
    if (ms > 3000) ms = 3000;
    ms *= SIM_SPEED;
    for (int t = 0; t < ms; t += 5) { sim_advance(5); pm_tick(); }
}

EXPORT(pm_w_api) int pm_w_api(void) {
    for (int i = 0; i < 4; i++) in_mem[i][sizeof in_mem[i] - 1] = 0;
    pm_buf_init(&out, out_mem, sizeof out_mem);
    return sim_api(in_mem[0], in_mem[1], in_mem[2], in_mem[3], &out, &out_type);
}

// Returns 1 and fills the store block when there is something new to keep.
EXPORT(pm_w_save) int pm_w_save(void) {
    if (!pm_dirty()) return 0;
    pm_export(&store);
    return 1;
}
