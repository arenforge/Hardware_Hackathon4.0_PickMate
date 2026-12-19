// The PickMate HTTP API as plain functions: path + body in, JSON out.
// The ESP32 web server and the laptop simulator both call pm_api(), so they always answer the same.
// docs/API.md lists every route.
#include "pm_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *J = "application/json";

static int fail(pm_buf_t *b, int status, const char *msg) {
    b->len = 0; b->overflow = false;
    pm_buf_printf(b, "{\"ok\":false,\"error\":");
    pm_buf_json_str(b, msg);
    pm_buf_printf(b, "}");
    return status;
}
static int done(pm_buf_t *b, const char *err) {
    if (err) return fail(b, 400, err);
    pm_buf_printf(b, "{\"ok\":true}");
    return 200;
}

static void put_order_fields(pm_buf_t *b, const pm_order_t *o) {
    pm_buf_printf(b, "\"id\":%u,\"sku\":", (unsigned)o->id);
    pm_buf_json_str(b, o->sku);
    pm_buf_printf(b, ",\"qty\":%ld,\"bay\":%d,\"note\":", (long)o->qty, (int)o->bay);
    pm_buf_json_str(b, o->note);
}

static void put_state(pm_buf_t *b, uint32_t since) {
    static const char *FAULT[] = { "none", "empty", "motor" };
    static const char *WAIT[] = { "none", "start", "changeover", "bays", "stock" };
    static const char *BAY[] = { "free", "filling", "ready" };
    const pm_config_t *c = &PM.cfg;
    uint32_t now = PM.hal->millis();

    pm_buf_printf(b, "{\"name\":\"PickMate\",\"fw\":\"%s\",\"sim\":%s,\"up\":%lu,\"epoch\":%lu,", PM_FW_VERSION, PM.sim ? "true" : "false",
                  (unsigned long)now, (unsigned long)pm_epoch());
    pm_buf_printf(b, "\"net\":{\"mode\":"); pm_buf_json_str(b, PM.netMode);
    pm_buf_printf(b, ",\"ip\":"); pm_buf_json_str(b, PM.netIp);
    pm_buf_printf(b, ",\"ssid\":"); pm_buf_json_str(b, PM.netSsid);
    pm_buf_printf(b, ",\"sta\":"); pm_buf_json_str(b, PM.netSta);
    pm_buf_printf(b, ",\"staIp\":"); pm_buf_json_str(b, PM.netStaIp);

    pm_buf_printf(b, "},\"m\":{\"state\":\"%s\",\"fault\":\"%s\",\"wait\":\"%s\",\"active\":%s,", pm_state_name(PM.state), FAULT[PM.fault], WAIT[PM.wait],
                  PM.active ? "true" : "false");
    uint32_t tail = 0;
    if (PM.state == PM_FLUSHING) {
        uint32_t duration = (uint32_t)(PM.dropper == 0 ? PM.cfg.transportAMs : PM.cfg.transportBMs);
        uint32_t elapsed = now - PM.transport_at;
        if (elapsed < duration) tail = duration - elapsed;
    }
    pm_buf_printf(b, "\"recovery\":%d,\"attempt\":%d,\"beltTailMs\":%lu,", PM.recovery_phase, PM.recovery_attempt, (unsigned long)tail);
    pm_buf_printf(b, "\"dropper\":%d,\"run\":[%d,%d,%d],", PM.dropper, PM.run_dir[0], PM.run_dir[1], PM.run_dir[2]);
    pm_buf_printf(b, "\"pulses\":[%lu,%lu],\"feeding\":%d,", (unsigned long)PM.pulses[0], (unsigned long)PM.pulses[1],
                  PM.active && PM.state == PM_FLUSHING ? PM.feeding : 0);
    pm_buf_printf(b, "\"orderId\":%u,\"sku\":", PM.active ? (unsigned)PM.job.id : 0u);
    pm_buf_json_str(b, PM.active ? PM.job.sku : "");
    pm_buf_printf(b, ",\"note\":"); pm_buf_json_str(b, PM.active ? PM.job.note : "");
    pm_buf_printf(b, ",\"target\":%ld,\"steps\":%ld,\"ir1\":%ld,\"ir2\":%ld,\"miss\":%ld,\"stray\":%ld,\"bay\":%d,",
                  PM.active ? (long)PM.job.qty : 0L, (long)PM.steps, (long)PM.ir1, (long)PM.ir2, (long)PM.miss, (long)PM.stray, PM.active ? PM.bay : -1);
    pm_buf_printf(b, "\"elapsed\":%lu,\"cycle\":%lu,\"drum\":%lu,\"servo\":%d,\"buzz\":%s,", PM.active ? (unsigned long)(now - PM.jobStart) : 0UL,
                  (unsigned long)PM.cycle, (unsigned long)PM.drumSlots, PM.servoDeg, PM.bzLeft > 0 ? "true" : "false");
    pm_buf_printf(b, "\"eye\":[%d,%d],", pm_eye(0), pm_eye(1));
    pm_buf_printf(b, "\"ir\":[%d,%d,%d],\"pockets\":\"", PM.hal->ir_level(PM_IR_DROP), PM.hal->ir_level(PM_IR_1), PM.hal->ir_level(PM_IR_2));
    for (int i = 0; i <= c->dEnd && i < PM_MAX_POCKETS; i++) {
        uint8_t f = PM.pk[i];
        char ch = (f & PK_MISSED) ? '4' : (f & PK_SEEN2) ? '3' : (f & PK_SEEN1) ? '2' : (f & PK_EXPECT) ? '1' : '0';
        pm_buf_printf(b, "%c", ch);
    }
    pm_buf_printf(b, "\"},\"loaded\":"); pm_buf_json_str(b, PM.loaded);

    pm_buf_printf(b, ",\"bays\":[");
    for (int i = 0; i < c->bayCount; i++) {          // only the bays that are switched on
        const pm_bay_t *y = &PM.bays[i];
        int32_t qty = y->state == PM_BAY_FILLING ? PM.ir1 : y->qty;
        pm_buf_printf(b, "%s{\"state\":\"%s\",\"orderId\":%u,\"sku\":", i ? "," : "", BAY[y->state > 2 ? 0 : y->state], (unsigned)y->orderId);
        pm_buf_json_str(b, y->sku);
        pm_buf_printf(b, ",\"qty\":%ld,\"result\":\"%s\"}", (long)qty, pm_result_name(y->result));
    }
    pm_buf_printf(b, "],\"queue\":[");
    for (int i = 0; i < PM.qlen; i++) { pm_buf_printf(b, "%s{", i ? "," : ""); put_order_fields(b, &PM.queue[i]); pm_buf_printf(b, "}"); }
    pm_buf_printf(b, "],\"skus\":[");
    for (int i = 0, n = 0; i < PM_MAX_SKUS; i++) {
        const pm_sku_t *s = &PM.skus[i];
        if (!s->used) continue;
        pm_buf_printf(b, "%s{\"slot\":%d,\"id\":", n++ ? "," : "", i); pm_buf_json_str(b, s->id);
        pm_buf_printf(b, ",\"name\":"); pm_buf_json_str(b, s->name);
        pm_buf_printf(b, ",\"stock\":%ld,\"reorder\":%ld,\"picked\":%ld}", (long)s->stock, (long)s->reorder, (long)s->picked);
    }
    pm_buf_printf(b, "],\"totals\":{\"orders\":%lu,\"pieces\":%lu},\"histN\":%lu,\"cfgN\":%lu,\"ev\":[", (unsigned long)PM.totalOrders,
                  (unsigned long)PM.totalPieces, (unsigned long)PM.histN, (unsigned long)PM.cfgN);
    uint32_t first = PM.evSeq > PM_EVENTS ? PM.evSeq - PM_EVENTS + 1 : 1;
    if (since + 1 > first) first = since + 1;
    for (uint32_t s = first, n = 0; s <= PM.evSeq; s++) {
        const pm_event_t *e = &PM.ev[(s - 1) % PM_EVENTS];
        pm_buf_printf(b, "%s{\"s\":%lu,\"t\":%lu,\"l\":%d,\"x\":", n++ ? "," : "", (unsigned long)e->seq, (unsigned long)e->ms, (int)e->level);
        pm_buf_json_str(b, e->text);
        pm_buf_printf(b, "}");
    }
    pm_buf_printf(b, "],\"seq\":%lu}", (unsigned long)PM.evSeq);
}

static void put_history(pm_buf_t *b) {
    pm_buf_printf(b, "{\"hist\":[");
    for (int k = 0; k < PM.histCount; k++) {
        const pm_hist_t *h = pm_hist_at(k);
        pm_buf_printf(b, "%s{\"id\":%u,\"sku\":", k ? "," : "", (unsigned)h->id); pm_buf_json_str(b, h->sku);
        pm_buf_printf(b, ",\"note\":"); pm_buf_json_str(b, h->note);
        pm_buf_printf(b, ",\"qty\":%ld,\"ir1\":%ld,\"ir2\":%ld,\"miss\":%ld,\"bay\":%d,\"result\":\"%s\",\"seconds\":%lu,\"epoch\":%lu}", (long)h->qty, (long)h->ir1,
                      (long)h->ir2, (long)h->miss, (int)h->bay, pm_result_name(h->result), (unsigned long)h->seconds, (unsigned long)h->epoch);
    }
    pm_buf_printf(b, "],\"moves\":[");
    for (int k = 0; k < PM.moveCount; k++) {
        const pm_move_t *m = &PM.moves[(PM.moveHead + PM_MOVES - 1 - k) % PM_MOVES];
        pm_buf_printf(b, "%s{\"epoch\":%lu,\"sku\":", k ? "," : "", (unsigned long)m->epoch); pm_buf_json_str(b, m->sku);
        pm_buf_printf(b, ",\"delta\":%ld,\"after\":%ld,\"reason\":", (long)m->delta, (long)m->after); pm_buf_json_str(b, m->reason);
        pm_buf_printf(b, "}");
    }
    pm_buf_printf(b, "]}");
}

static void put_csv(pm_buf_t *b) {
    pm_buf_printf(b, "order,screw,ordered,ir1,ir2,empty_grooves,bay,result,seconds,finished_epoch,note\n");
    for (int k = 0; k < PM.histCount; k++) {
        const pm_hist_t *h = pm_hist_at(k);
        pm_buf_printf(b, "%u,%s,%ld,%ld,%ld,%ld,%d,%s,%lu,%lu,\"", (unsigned)h->id, h->sku, (long)h->qty, (long)h->ir1, (long)h->ir2, (long)h->miss, h->bay + 1,
                      pm_result_name(h->result), (unsigned long)h->seconds, (unsigned long)h->epoch);
        for (const char *p = h->note; *p; p++) pm_buf_printf(b, *p == '"' ? "\"\"" : "%c", *p);
        pm_buf_printf(b, "\"\n");
    }
}

static void put_config(pm_buf_t *b) {
    pm_buf_printf(b, "{\"cfg\":{");
    for (int i = 0; i < PM_CFG_NKEYS; i++)
        pm_buf_printf(b, "%s\"%s\":%ld", i ? "," : "", PM_CFG_KEYS[i].key, (long)*(const int32_t *)((const char *)&PM.cfg + PM_CFG_KEYS[i].off));
    pm_buf_printf(b, "},\"limits\":{");
    for (int i = 0; i < PM_CFG_NKEYS; i++)
        pm_buf_printf(b, "%s\"%s\":[%ld,%ld,%ld]", i ? "," : "", PM_CFG_KEYS[i].key, (long)PM_CFG_KEYS[i].min, (long)PM_CFG_KEYS[i].max, (long)PM_CFG_KEYS[i].def);
    pm_buf_printf(b, "}}");
}

static uint32_t query_u32(const char *query, const char *key) {
    if (!query) return 0;
    size_t n = strlen(key);
    for (const char *p = query; *p; ) {
        if (strncmp(p, key, n) == 0 && p[n] == '=') return (uint32_t)strtoul(p + n + 1, NULL, 10);
        p = strchr(p, '&');
        if (!p) break;
        p++;
    }
    return 0;
}

int pm_api(const char *method, const char *path, const char *query, const char *body, pm_buf_t *b, const char **ctype) {
    *ctype = J;
    b->len = 0; b->overflow = false;
    if (b->cap) b->p[0] = 0;
    bool get = strcmp(method, "GET") == 0, post = strcmp(method, "POST") == 0;
    char s1[PM_NAME_LEN], s2[PM_NAME_LEN];
    int32_t a = 0, c = 0;
    int status = 200;

    if (get && strcmp(path, "/api/info") == 0) pm_buf_printf(b, "{\"name\":\"PickMate\",\"fw\":\"%s\",\"sim\":%s}", PM_FW_VERSION, PM.sim ? "true" : "false");
    else if (get && strcmp(path, "/api/state") == 0) put_state(b, query_u32(query, "since"));
    else if (get && strcmp(path, "/api/history") == 0) put_history(b);
    else if (get && strcmp(path, "/api/history.csv") == 0) { *ctype = "text/csv; charset=utf-8"; put_csv(b); }
    else if (get && strcmp(path, "/api/config") == 0) put_config(b);
    else if (!post) return fail(b, 404, "No such address");
    else if (strcmp(path, "/api/order") == 0) {
        if (!pm_json_str(body, "sku", s1, PM_ID_LEN)) return fail(b, 400, "Choose a screw");
        if (!pm_json_int(body, "qty", &a)) return fail(b, 400, "Enter how many screws you need");
        if (!pm_json_int(body, "bay", &c)) c = -1;
        if (!pm_json_str(body, "note", s2, PM_NOTE_LEN)) s2[0] = 0;
        uint16_t id = 0;
        const char *err = pm_order_add(s1, a, (int)c, s2, &id);
        if (err) return fail(b, 400, err);
        pm_buf_printf(b, "{\"ok\":true,\"id\":%u}", (unsigned)id);
    }
    else if (strcmp(path, "/api/order/cancel") == 0) {
        if (!pm_json_int(body, "id", &a)) return fail(b, 400, "Missing order number");
        status = done(b, pm_order_cancel((uint16_t)a));
    }
    else if (strcmp(path, "/api/control") == 0) {
        if (!pm_json_str(body, "action", s1, sizeof s1)) return fail(b, 400, "Missing action");
        if (strcmp(s1, "time") == 0) { if (pm_json_int(body, "epoch", &a) && a > 1700000000) pm_set_epoch((uint32_t)a); status = done(b, NULL); }
        else status = done(b, pm_control(s1));
    }
    else if (strcmp(path, "/api/bay/clear") == 0) {
        if (!pm_json_int(body, "bay", &a)) a = -1;
        status = done(b, pm_bay_clear((int)a));
    }
    else if (strcmp(path, "/api/load") == 0) {
        if (!pm_json_str(body, "sku", s1, PM_ID_LEN)) return fail(b, 400, "Choose a screw");
        status = done(b, pm_load(s1));
    }
    else if (strcmp(path, "/api/stock") == 0) {
        if (!pm_json_str(body, "sku", s1, PM_ID_LEN)) return fail(b, 400, "Choose a screw");
        if (!pm_json_str(body, "reason", s2, PM_NOTE_LEN)) s2[0] = 0;
        if (pm_json_int(body, "delta", &a)) status = done(b, pm_stock(s1, a, true, s2));
        else if (pm_json_int(body, "set", &a)) status = done(b, pm_stock(s1, a, false, s2));
        else return fail(b, 400, "Enter a number");
    }
    else if (strcmp(path, "/api/sku") == 0) {
        if (!pm_json_str(body, "id", s1, sizeof s1)) return fail(b, 400, "The screw needs a short code");
        if (!pm_json_str(body, "name", s2, sizeof s2)) s2[0] = 0;
        bool hs = pm_json_int(body, "stock", &a), hr = pm_json_int(body, "reorder", &c);
        status = done(b, pm_sku_upsert(s1, s2, a, hs, c, hr));
    }
    else if (strcmp(path, "/api/sku/delete") == 0) {
        if (!pm_json_str(body, "id", s1, PM_ID_LEN)) return fail(b, 400, "Choose a screw");
        status = done(b, pm_sku_delete(s1));
    }
    else if (strcmp(path, "/api/jog") == 0) {
        if (!pm_json_str(body, "axis", s1, sizeof s1)) return fail(b, 400, "Missing axis");
        if (!pm_json_int(body, "n", &a)) a = 1;
        status = done(b, pm_jog(s1, a));
    }
    else if (strcmp(path, "/api/config") == 0) status = done(b, pm_config_set(body));
    else if (strcmp(path, "/api/config/reset") == 0) {
        if (PM.active) return fail(b, 400, "Wait for the running order to finish before changing settings");
        pm_config_defaults(&PM.cfg); PM.cfgN++; PM.dirty = true;
        status = done(b, NULL);
    }
    else return fail(b, 404, "No such address");

    if (b->overflow) return fail(b, 500, "Reply did not fit in memory");
    return status;
}
