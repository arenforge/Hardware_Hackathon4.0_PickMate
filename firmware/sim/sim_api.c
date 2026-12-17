// What the simulator adds on top of the real API: knobs for the pretend machine (/api/sim)
// and a stand-in for the Wi-Fi page (/api/wifi). Everything else goes straight to pm_api().
// Used by both the laptop simulator (sim_main.c) and the in-browser one (wasm_main.c).
#include "sim_hal.h"
#include <string.h>

int SIM_SPEED = 1;

static int pct(double v) { return (int)(v * 100.0 + 0.5); }

static void tray_from_stock(void) {                 // the pretend tray holds what the stock list says
    const pm_sku_t *s = pm_sku_find(pm_loaded());
    SIM.tray = s ? (int)s->stock : 0;
}

void sim_sync_tray(void) { tray_from_stock(); }

static void put_sim(pm_buf_t *b) {
    pm_buf_printf(b, "{\"ok\":true,\"tray\":%d,\"missRate\":%d,\"ir1Blind\":%d,\"ir2Blind\":%d,\"speed\":%d,\"box\":[%d,%d,%d,%d],\"lost\":%d,\"drops\":%d}",
                  SIM.tray, pct(SIM.missRate), pct(SIM.ir1Blind), pct(SIM.ir2Blind), SIM_SPEED, SIM.box[0], SIM.box[1], SIM.box[2], SIM.box[3], SIM.lost, SIM.drops);
}

int sim_api(const char *method, const char *path, const char *query, const char *body, pm_buf_t *b, const char **ctype) {
    bool post = strcmp(method, "POST") == 0;
    if (strcmp(path, "/api/sim") == 0) {
        *ctype = "application/json"; b->len = 0; b->overflow = false;
        int32_t v;
        if (post && body) {
            if (pm_json_int(body, "tray", &v)) { if (v < 0) tray_from_stock(); else SIM.tray = v > 100000 ? 100000 : (int)v; }
            if (pm_json_int(body, "missRate", &v) && v >= 0 && v <= 100) SIM.missRate = v / 100.0;
            if (pm_json_int(body, "ir1Blind", &v) && v >= 0 && v <= 100) SIM.ir1Blind = v / 100.0;
            if (pm_json_int(body, "ir2Blind", &v) && v >= 0 && v <= 100) SIM.ir2Blind = v / 100.0;
            if (pm_json_int(body, "speed", &v) && v >= 1 && v <= 20) SIM_SPEED = (int)v;
        }
        put_sim(b);
        return 200;
    }
    if (strcmp(path, "/api/wifi") == 0) {
        *ctype = "application/json"; b->len = 0; b->overflow = false;
        if (post) pm_buf_printf(b, "{\"ok\":false,\"error\":\"Wi-Fi can only be set on the real board\"}");
        else pm_buf_printf(b, "{\"ok\":true,\"ap\":\"PickMate\",\"apIp\":\"192.168.4.1\",\"host\":\"pickmate.local\",\"ssid\":\"\",\"connected\":false,\"ip\":\"\"}");
        return post ? 400 : 200;
    }
    int status = pm_api(method, path, query, body, b, ctype);
    // Loading another screw or counting the stock changes what is in the pretend tray too.
    if (post && status == 200 && (strcmp(path, "/api/load") == 0 || strcmp(path, "/api/stock") == 0 || strcmp(path, "/api/sku") == 0)) tray_from_stock();
    if (post && status == 200 && strcmp(path, "/api/bay/clear") == 0)       // someone took the screws out
        for (int i = 0; i < PM_BAYS; i++) if (pm_bay(i)->state == PM_BAY_FREE) SIM.box[i] = 0;
    return status;
}
