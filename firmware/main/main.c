// PickMate on the Glyph S3 Lucid.
// This file only glues things together: flash storage, the machine loop, Wi-Fi and the web server.
// What the machine does is in components/pm_core; how the pins are driven is in hal_esp.c.
#include "app.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "pickmate";
static SemaphoreHandle_t core_mutex;
static pm_persist_t store;              // stock, settings, finished orders: what survives a power cut

void core_lock(void)   { xSemaphoreTake(core_mutex, portMAX_DELAY); }
void core_unlock(void) { xSemaphoreGive(core_mutex); }

static bool load_store(void) {
    nvs_handle_t h;
    if (nvs_open("pickmate", NVS_READONLY, &h) != ESP_OK) return false;
    size_t n = sizeof store;
    bool ok = nvs_get_blob(h, "state", &store, &n) == ESP_OK && n == sizeof store;
    nvs_close(h);
    return ok;
}
static void save_store(void) {
    nvs_handle_t h;
    if (nvs_open("pickmate", NVS_READWRITE, &h) != ESP_OK) { ESP_LOGW(TAG, "could not open flash storage"); return; }
    if (nvs_set_blob(h, "state", &store, sizeof store) != ESP_OK || nvs_commit(h) != ESP_OK) ESP_LOGW(TAG, "could not save to flash");
    nvs_close(h);
}

static void machine_task(void *arg) {
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    uint32_t dirty_since = 0;
    for (;;) {
        bool save = false;
        core_lock();
        pm_tick();
        hal_esp_sync_config();
        if (pm_dirty()) {
            // wait for things to go quiet before writing, so a burst of changes costs one flash write
            uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
            if (!dirty_since) dirty_since = now ? now : 1;
            else if (now - dirty_since > 3000) { pm_export(&store); dirty_since = 0; save = true; }
        }
        core_unlock();
        if (save) save_store();
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(5));
    }
}

void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); err = nvs_flash_init(); }
    ESP_ERROR_CHECK(err);

    core_mutex = xSemaphoreCreateMutex();
    bool have = load_store();
    const pm_hal_t *hal = hal_esp_init();
    pm_init(hal, have ? &store : NULL, false);
    hal_esp_sync_config();
    ESP_LOGI(TAG, "PickMate %s, %s", PM_FW_VERSION, have ? "saved data loaded" : "factory settings");

    xTaskCreate(machine_task, "machine", 4096, NULL, 6, NULL);
    net_start();
    web_start();
    lcd_start();
}
