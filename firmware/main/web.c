// The web server on the board. /api/* goes to the core (pm_api), /api/wifi to net.c,
// and everything else is the web app, served from the copy packed into the firmware.
#include "app.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "web";
static char out_mem[24 * 1024];         // one reply at a time: the server handles requests one after another
#define BODY_MAX 1024

static void cors(httpd_req_t *req) {
    // lets a copy of the web app opened from a laptop or a hosted page talk to the board
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Private-Network", "true");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}

static esp_err_t api_handler(httpd_req_t *req) {
    static char body[BODY_MAX + 1];
    char path[96];
    const char *q = strchr(req->uri, '?');
    size_t plen = q ? (size_t)(q - req->uri) : strlen(req->uri);
    if (plen >= sizeof path) plen = sizeof path - 1;
    memcpy(path, req->uri, plen); path[plen] = 0;
    const char *query = q ? q + 1 : "";

    cors(req);
    if (req->method == HTTP_OPTIONS) { httpd_resp_set_status(req, "204 No Content"); return httpd_resp_send(req, NULL, 0); }

    body[0] = 0;
    if (req->method == HTTP_POST) {
        if (req->content_len > BODY_MAX) { httpd_resp_set_status(req, "400 Bad Request"); httpd_resp_set_type(req, "application/json"); return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Request too large\"}"); }
        size_t got = 0;
        while (got < req->content_len) {
            int r = httpd_req_recv(req, body + got, req->content_len - got);
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            if (r <= 0) return ESP_FAIL;
            got += (size_t)r;
        }
        body[got] = 0;
    }

    pm_buf_t out; pm_buf_init(&out, out_mem, sizeof out_mem);
    const char *ctype = "application/json";
    const char *method = req->method == HTTP_POST ? "POST" : "GET";
    int status = 200;
    if (strcmp(path, "/api/wifi") == 0) {
        if (req->method == HTTP_POST) {
            char ssid[33] = "", pass[65] = "";
            pm_json_str(body, "ssid", ssid, sizeof ssid); pm_json_str(body, "pass", pass, sizeof pass);
            const char *err = net_join(ssid, pass);
            if (err) { status = 400; pm_buf_printf(&out, "{\"ok\":false,\"error\":"); pm_buf_json_str(&out, err); pm_buf_printf(&out, "}"); }
            else pm_buf_printf(&out, "{\"ok\":true}");
        } else net_info_json(&out);
    } else {
        core_lock();
        status = pm_api(method, path, query, body, &out, &ctype);
        core_unlock();
    }
    httpd_resp_set_status(req, status == 200 ? "200 OK" : status == 400 ? "400 Bad Request" : status == 404 ? "404 Not Found" : "500 Internal Server Error");
    httpd_resp_set_type(req, ctype);
    return httpd_resp_send(req, out.p, (ssize_t)out.len);
}

static esp_err_t file_handler(httpd_req_t *req) {
    char path[96];
    size_t n = strcspn(req->uri, "?#");
    if (n >= sizeof path) n = sizeof path - 1;
    memcpy(path, req->uri, n); path[n] = 0;
    if (strcmp(path, "/") == 0) strcpy(path, "/index.html");
    for (int i = 0; i < WEB_ASSET_COUNT; i++) {
        const web_asset_t *a = &WEB_ASSETS[i];
        if (strcmp(a->path, path) != 0) continue;
        httpd_resp_set_type(req, a->type);
        if (a->gzip) httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
        httpd_resp_set_hdr(req, "Cache-Control", strstr(path, "/fonts/") ? "max-age=604800" : "no-cache");
        return httpd_resp_send(req, (const char *)a->data, (ssize_t)a->len);
    }
    httpd_resp_set_status(req, "404 Not Found");
    return httpd_resp_sendstr(req, "Not found");
}

void web_start(void) {
    httpd_handle_t server = NULL;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 8;
    cfg.lru_purge_enable = true;        // phones open several connections; drop the oldest instead of refusing new ones
    if (httpd_start(&server, &cfg) != ESP_OK) { ESP_LOGE(TAG, "the web server did not start"); return; }
    static const httpd_uri_t routes[] = {
        { .uri = "/api/*", .method = HTTP_GET,     .handler = api_handler },
        { .uri = "/api/*", .method = HTTP_POST,    .handler = api_handler },
        { .uri = "/api/*", .method = HTTP_OPTIONS, .handler = api_handler },
        { .uri = "/*",     .method = HTTP_GET,     .handler = file_handler },
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) httpd_register_uri_handler(server, &routes[i]);
    ESP_LOGI(TAG, "web app ready, %d files", WEB_ASSET_COUNT);
}
