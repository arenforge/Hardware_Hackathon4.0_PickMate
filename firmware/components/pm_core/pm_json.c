// Tiny JSON writer and a reader for flat objects like {"sku":"M4x10","qty":12}.
// Enough for the PickMate API, with no heap use.
#include "pm_core.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pm_buf_init(pm_buf_t *b, char *mem, size_t cap) {
    b->p = mem; b->cap = cap; b->len = 0; b->overflow = false;
    if (cap) mem[0] = 0;
}

void pm_buf_printf(pm_buf_t *b, const char *fmt, ...) {
    if (b->overflow || b->len + 1 >= b->cap) { b->overflow = true; return; }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->p + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= b->cap - b->len) { b->overflow = true; b->p[b->len] = 0; return; }
    b->len += (size_t)n;
}

void pm_buf_json_str(pm_buf_t *b, const char *s) {
    pm_buf_printf(b, "\"");
    for (const unsigned char *c = (const unsigned char *)(s ? s : ""); *c; c++) {
        if (*c == '"' || *c == '\\') pm_buf_printf(b, "\\%c", *c);
        else if (*c == '\n') pm_buf_printf(b, "\\n");
        else if (*c < 0x20) pm_buf_printf(b, " ");
        else pm_buf_printf(b, "%c", *c);          // UTF-8 bytes pass through untouched
    }
    pm_buf_printf(b, "\"");
}

// ---- reader -------------------------------------------------------------
static const char *ws(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++; return p; }

// p points at the opening quote. Copies the decoded string to out (if given). Returns the char after the closing quote, or NULL.
static const char *read_str(const char *p, char *out, size_t n) {
    if (*p != '"') return NULL;
    size_t o = 0;
    for (p++; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\') {
            p++;
            if (!*p) return NULL;
            switch (*p) {
                case 'n': c = '\n'; break;
                case 't': c = ' '; break;
                case 'r': c = ' '; break;
                case 'u': {                      // \uXXXX: keep ASCII, turn the rest into UTF-8
                    unsigned v = 0;
                    for (int i = 1; i <= 4; i++) {
                        char h = p[i];
                        if (!h) return NULL;
                        v = v * 16 + (unsigned)(h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
                    }
                    p += 4;
                    if (v < 0x80) c = (char)v;
                    else {
                        char u[3]; int k = 0;
                        if (v < 0x800) { u[k++] = (char)(0xC0 | (v >> 6)); }
                        else { u[k++] = (char)(0xE0 | (v >> 12)); u[k++] = (char)(0x80 | ((v >> 6) & 0x3F)); }
                        u[k++] = (char)(0x80 | (v & 0x3F));
                        for (int i = 0; i < k - 1; i++) if (out && o + 1 < n) out[o++] = u[i];
                        c = u[k - 1];
                    }
                    break;
                }
                default: c = *p;
            }
        }
        if (out && o + 1 < n) out[o++] = c;
    }
    if (*p != '"') return NULL;
    if (out && n) out[o] = 0;
    return p + 1;
}

// Skips one value of any kind. Returns the char after it, or NULL.
static const char *skip_value(const char *p) {
    p = ws(p);
    if (*p == '"') return read_str(p, NULL, 0);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        for (; *p; p++) {
            if (*p == '"') { p = read_str(p, NULL, 0); if (!p) return NULL; p--; }
            else if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') { if (--depth == 0) return p + 1; }
        }
        return NULL;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p;
}

// Finds a top-level key. Returns a pointer to the start of its value, or NULL.
static const char *find_key(const char *body, const char *key) {
    if (!body) return NULL;
    const char *p = ws(body);
    if (*p != '{') return NULL;
    p = ws(p + 1);
    while (*p && *p != '}') {
        char k[32];
        p = read_str(p, k, sizeof k);
        if (!p) return NULL;
        p = ws(p);
        if (*p != ':') return NULL;
        p = ws(p + 1);
        if (strcmp(k, key) == 0) return p;
        p = skip_value(p);
        if (!p) return NULL;
        p = ws(p);
        if (*p == ',') p = ws(p + 1);
    }
    return NULL;
}

bool pm_json_str(const char *body, const char *key, char *out, size_t n) {
    const char *v = find_key(body, key);
    if (!v || *v != '"') return false;
    return read_str(v, out, n) != NULL;
}

bool pm_json_int(const char *body, const char *key, int32_t *out) {
    const char *v = find_key(body, key);
    if (!v) return false;
    if (strncmp(v, "true", 4) == 0) { *out = 1; return true; }
    if (strncmp(v, "false", 5) == 0) { *out = 0; return true; }
    char tmp[24];
    if (*v == '"') { if (!read_str(v, tmp, sizeof tmp)) return false; v = tmp; }   // "12" is accepted too
    char *end;
    double d = strtod(v, &end);
    if (end == v) return false;
    if (d > 2000000000.0 || d < -2000000000.0) return false;
    *out = (int32_t)(d < 0 ? d - 0.5 : d + 0.5);
    return true;
}
