# The machine logic and the HTTP API. Plain C with no ESP32 calls, so the same files also
# build on a laptop (firmware/sim) and as WebAssembly for the browser demo.
idf_component_register(SRCS "pm_core.c" "pm_api.c" "pm_json.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS ".")
