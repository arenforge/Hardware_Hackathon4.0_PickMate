// PickMate on a laptop: the real firmware core, a pretend machine, and a small web server.
//   make run     then open http://localhost:8080
// The web app cannot tell this apart from the board, so the whole thing can be built and
// rehearsed before the ESP32 is wired up.
#include "pm_core.h"
#include "sim_hal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static const char *web_dir = "../../webapp";
static const char *state_file = NULL;
static char out_mem[32768];

static uint64_t real_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static const char *mime(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) return "application/octet-stream";
    if (!strcmp(dot, ".html")) return "text/html; charset=utf-8";
    if (!strcmp(dot, ".css")) return "text/css; charset=utf-8";
    if (!strcmp(dot, ".js")) return "application/javascript; charset=utf-8";
    if (!strcmp(dot, ".svg")) return "image/svg+xml";
    if (!strcmp(dot, ".json")) return "application/json";
    if (!strcmp(dot, ".woff2")) return "font/woff2";
    if (!strcmp(dot, ".png")) return "image/png";
    if (!strcmp(dot, ".ico")) return "image/x-icon";
    if (!strcmp(dot, ".wasm")) return "application/wasm";
    return "application/octet-stream";
}

static void send_all(int fd, const void *data, size_t n) {
    const char *p = data;
    while (n > 0) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) return;
        p += w; n -= (size_t)w;
    }
}

static void reply(int fd, int status, const char *ctype, const void *body, size_t len) {
    char head[320];
    const char *text = status == 200 ? "OK" : status == 204 ? "No Content" : status == 400 ? "Bad Request" : status == 404 ? "Not Found" : "Error";
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                     "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: Content-Type\r\nConnection: close\r\n\r\n",
                     status, text, ctype, len);
    send_all(fd, head, (size_t)n);
    if (len) send_all(fd, body, len);
}

static void serve_file(int fd, const char *path) {
    char full[600];
    if (strstr(path, "..")) { reply(fd, 404, "text/plain", "Not found", 9); return; }
    snprintf(full, sizeof full, "%s%s", web_dir, strcmp(path, "/") == 0 ? "/index.html" : path);
    FILE *f = fopen(full, "rb");
    struct stat st;
    if (!f || fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode)) { if (f) fclose(f); reply(fd, 404, "text/plain", "Not found", 9); return; }
    char *buf = malloc((size_t)st.st_size + 1);
    size_t got = buf ? fread(buf, 1, (size_t)st.st_size, f) : 0;
    fclose(f);
    reply(fd, 200, mime(full), buf, got);
    free(buf);
}

static void handle(int fd) {
    static char req[16384];
    size_t have = 0, body_at = 0, body_len = 0;
    struct timeval tv = { 2, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    for (;;) {
        ssize_t r = recv(fd, req + have, sizeof req - 1 - have, 0);
        if (r <= 0) return;
        have += (size_t)r; req[have] = 0;
        if (!body_at) {
            char *end = strstr(req, "\r\n\r\n");
            if (end) {
                body_at = (size_t)(end - req) + 4;
                for (char *p = req; p < end; p++)
                    if ((p == req || p[-1] == '\n') && strncasecmp(p, "Content-Length:", 15) == 0) body_len = (size_t)strtoul(p + 15, NULL, 10);
            }
        }
        if (body_at && have >= body_at + body_len) break;
        if (have >= sizeof req - 1) { reply(fd, 400, "text/plain", "Too large", 9); return; }
    }
    char method[8] = "", target[512] = "";
    if (sscanf(req, "%7s %511s", method, target) != 2) return;
    char *query = strchr(target, '?');
    if (query) *query++ = 0;

    if (strcmp(method, "OPTIONS") == 0) { reply(fd, 204, "text/plain", "", 0); return; }
    if (strncmp(target, "/api/", 5) == 0) {
        pm_buf_t out; pm_buf_init(&out, out_mem, sizeof out_mem);
        const char *ctype = "application/json";
        int status = sim_api(method, target, query, req + body_at, &out, &ctype);
        reply(fd, status, ctype, out.p, out.len);
        return;
    }
    serve_file(fd, target);
}

static void save_state(void) {
    if (!state_file) { pm_persist_t tmp; pm_export(&tmp); return; }
    static pm_persist_t p;
    pm_export(&p);
    FILE *f = fopen(state_file, "wb");
    if (f) { fwrite(&p, sizeof p, 1, f); fclose(f); }
}

int main(int argc, char **argv) {
    int port = 8080;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--web") && i + 1 < argc) web_dir = argv[++i];
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) state_file = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) SIM_SPEED = atoi(argv[++i]);
        else { printf("usage: pickmate-sim [--port 8080] [--web ../../webapp] [--state file] [--speed 1..20]\n"); return 1; }
    }
    if (SIM_SPEED < 1 || SIM_SPEED > 20) SIM_SPEED = 1;
    signal(SIGPIPE, SIG_IGN);

    static pm_persist_t saved;
    bool have = false;
    if (state_file) { FILE *f = fopen(state_file, "rb"); if (f) { have = fread(&saved, sizeof saved, 1, f) == 1; fclose(f); } }
    sim_reset((unsigned)time(NULL));
    pm_init(&SIM_HAL, have ? &saved : NULL, true);
    pm_set_epoch((uint32_t)time(NULL));
    pm_set_net("sim", "127.0.0.1", "laptop simulator", "", "");
    sim_sync_tray();
    sim_prime();

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_ANY); addr.sin_port = htons((uint16_t)port);
    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(srv, 16) != 0) { perror("cannot open the port"); return 1; }
    printf("PickMate simulator %s\n  web app:  http://localhost:%d\n  files:    %s\n  Ctrl+C to stop\n", PM_FW_VERSION, port, web_dir);
    fflush(stdout);

    uint64_t last = real_ms(), dirty_since = 0, owed = 0;   // owed: pretend time not run yet, in ms
    for (;;) {
        fd_set rd; FD_ZERO(&rd); FD_SET(srv, &rd);
        struct timeval tv = { 0, 5000 };
        if (select(srv + 1, &rd, NULL, NULL, &tv) > 0) {
            int fd = accept(srv, NULL, NULL);
            if (fd >= 0) { handle(fd); close(fd); }
        }
        uint64_t now = real_ms();
        owed += (now - last) * (uint64_t)SIM_SPEED;
        last = now;
        if (owed > 3000) owed = 3000;
        // run whole 5 ms ticks and keep the remainder, so the pretend clock does not run ahead of the real one
        for (; owed >= 5; owed -= 5) { sim_advance(5); pm_tick(); }
        if (pm_dirty()) { if (!dirty_since) dirty_since = now; if (now - dirty_since > 1500) { save_state(); dirty_since = 0; } }
    }
}
