// Wi-Fi. The board always runs its own network (PickMate, 192.168.4.1) so a phone can reach it
// anywhere. It can also join an existing network; that name and password are kept in flash.
#include "app.h"
#include "pins.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
#if __has_include("mdns.h")
#include "mdns.h"
#define HAVE_MDNS 1
#endif

static const char *TAG = "net";
static char sta_ssid[33], sta_pass[65], sta_ip[20];
static bool sta_joined;
static int  sta_tries;
static esp_timer_handle_t retry_timer;

static void publish(void) {
    core_lock();
    if (sta_joined) pm_set_net("wifi", sta_ip, sta_ssid, "joined", sta_ip);
    else pm_set_net("own", "192.168.4.1", PM_AP_SSID, sta_ssid[0] ? "joining" : "off", "");
    core_unlock();
}

static void retry_cb(void *arg) { (void)arg; if (sta_ssid[0]) esp_wifi_connect(); }

static void apply_sta(void) {
    wifi_config_t sta = { 0 };
    strlcpy((char *)sta.sta.ssid, sta_ssid, sizeof sta.sta.ssid);
    strlcpy((char *)sta.sta.password, sta_pass, sizeof sta.sta.password);
    esp_wifi_set_config(WIFI_IF_STA, &sta);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (sta_ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        sta_joined = false; sta_ip[0] = 0;
        publish();
        if (sta_ssid[0]) {
            // Searching for a network makes the board's own network stutter, so back off after a few tries.
            esp_timer_stop(retry_timer);
            esp_timer_start_once(retry_timer, (++sta_tries <= 5 ? 2 : 30) * 1000000ULL);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        snprintf(sta_ip, sizeof sta_ip, IPSTR, IP2STR(&e->ip_info.ip));
        sta_joined = true; sta_tries = 0;
        ESP_LOGI(TAG, "joined %s as %s", sta_ssid, sta_ip);
        publish();
    }
}

void net_start(void) {
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
        size_t n = sizeof sta_ssid; if (nvs_get_str(h, "ssid", sta_ssid, &n) != ESP_OK) sta_ssid[0] = 0;
        n = sizeof sta_pass;        if (nvs_get_str(h, "pass", sta_pass, &n) != ESP_OK) sta_pass[0] = 0;
        nvs_close(h);
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();
    esp_netif_t *sta_if = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(sta_if, PM_HOSTNAME);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    const esp_timer_create_args_t t = { .callback = retry_cb, .name = "wifi-retry" };
    esp_timer_create(&t, &retry_timer);

    wifi_config_t ap = { .ap = { .ssid = PM_AP_SSID, .password = PM_AP_PASS, .channel = 6, .max_connection = 8, .authmode = WIFI_AUTH_WPA2_PSK } };
    ap.ap.ssid_len = (uint8_t)strlen(PM_AP_SSID);
    if (strlen(PM_AP_PASS) < 8) { ap.ap.authmode = WIFI_AUTH_OPEN; ap.ap.password[0] = 0; }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    apply_sta();
    ESP_ERROR_CHECK(esp_wifi_start());
    publish();
    ESP_LOGI(TAG, "own network \"%s\" is up: http://192.168.4.1", PM_AP_SSID);

#ifdef HAVE_MDNS
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(PM_HOSTNAME);
        mdns_instance_name_set("PickMate");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
#endif
}

void net_where(char *ssid, size_t ssid_size, char *ip, size_t ip_size) {
    snprintf(ssid, ssid_size, "%s", sta_joined ? sta_ssid : PM_AP_SSID);
    snprintf(ip, ip_size, "%s", sta_joined ? sta_ip : "192.168.4.1");
}

void net_info_json(pm_buf_t *out) {
    pm_buf_printf(out, "{\"ok\":true,\"ap\":");   pm_buf_json_str(out, PM_AP_SSID);
    pm_buf_printf(out, ",\"apIp\":\"192.168.4.1\",\"host\":\"%s.local\",\"ssid\":", PM_HOSTNAME); pm_buf_json_str(out, sta_ssid);
    pm_buf_printf(out, ",\"connected\":%s,\"ip\":", sta_joined ? "true" : "false"); pm_buf_json_str(out, sta_ip);
    pm_buf_printf(out, "}");
}

const char *net_join(const char *ssid, const char *pass) {
    if (strlen(ssid) > 32) return "The network name is too long";
    if (strlen(pass) > 63) return "The password is too long";
    if (pass[0] && strlen(pass) < 8) return "A Wi-Fi password has at least 8 characters";
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return "Could not open the flash storage";
    nvs_set_str(h, "ssid", ssid); nvs_set_str(h, "pass", pass);
    nvs_commit(h); nvs_close(h);

    strlcpy(sta_ssid, ssid, sizeof sta_ssid); strlcpy(sta_pass, pass, sizeof sta_pass);
    sta_tries = 0;
    esp_timer_stop(retry_timer);
    esp_wifi_disconnect();              // if it was joined, the disconnect event starts the new attempt
    apply_sta();
    if (sta_ssid[0]) esp_wifi_connect();
    publish();
    return NULL;
}
