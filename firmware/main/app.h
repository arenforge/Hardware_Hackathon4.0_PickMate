// Shared between the files in main/.
#pragma once
#include "pm_core.h"
#include <stddef.h>

// The core is not thread-safe. Every call into pm_* from outside the machine task goes between these two.
void core_lock(void);
void core_unlock(void);

// hal_esp.c
const pm_hal_t *hal_esp_init(void);
void hal_esp_exit_counts(uint32_t out[2]); // non-consuming totals since boot
const pm_hal_t *hal_esp_init_view(void); // read existing callbacks; never initialise hardware
void            hal_esp_sync_config(void);      // call after every pm_tick: sensor settings and the status light

// net.c
void        net_start(void);
void        net_info_json(pm_buf_t *out);       // GET /api/wifi
const char *net_join(const char *ssid, const char *pass);   // POST /api/wifi. "" forgets the network. NULL = ok

void        net_where(char *ssid, size_t ssid_size, char *ip, size_t ip_size);   // the network and address to open the app on

// lcd.c
void lcd_start(void);

// web.c
void web_start(void);

// web_assets.c, written by tools/embed_web.py at build time
typedef struct { const char *path, *type; const unsigned char *data; size_t len; int gzip; } web_asset_t;
extern const web_asset_t WEB_ASSETS[];
extern const int WEB_ASSET_COUNT;
