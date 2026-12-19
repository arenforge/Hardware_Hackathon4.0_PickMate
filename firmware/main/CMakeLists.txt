# The web app (../../webapp) is packed into the firmware as gzipped C arrays at build time.
set(WEB_DIR ${CMAKE_CURRENT_LIST_DIR}/../../webapp)
set(WEB_C ${CMAKE_CURRENT_BINARY_DIR}/web_assets.c)

idf_component_register(SRCS "main.c" "hal_esp.c" "net.c" "web.c" "lcd.c" "lcd_screen.c" ${WEB_C}
                       INCLUDE_DIRS "."
                       REQUIRES pm_core esp_driver_gpio esp_driver_ledc esp_driver_rmt esp_driver_spi esp_timer esp_wifi esp_netif esp_event nvs_flash esp_http_server)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(GLOB WEB_FILES ${WEB_DIR}/*.html ${WEB_DIR}/css/*.css ${WEB_DIR}/js/app.js ${WEB_DIR}/fonts/*.woff2)
    add_custom_command(OUTPUT ${WEB_C}
                       COMMAND ${PYTHON} ${CMAKE_CURRENT_LIST_DIR}/../../tools/embed_web.py ${WEB_DIR} ${WEB_C}
                       DEPENDS ${WEB_FILES} ${CMAKE_CURRENT_LIST_DIR}/../../tools/embed_web.py
                       COMMENT "Packing the web app into the firmware"
                       VERBATIM)
    set_source_files_properties(${WEB_C} PROPERTIES GENERATED TRUE)
endif()
