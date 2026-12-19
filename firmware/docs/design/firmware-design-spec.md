# Firmware Design Specification — firmware

> **Document status:** complete, all checks passed.

| Field | Value |
| --- | --- |
| Document ID | FDS-FIRMWARE-001 |
| Project | firmware |
| PIR revision | 4663e518a791ea40e40e107519ac7502 |
| Board | ESP32-S3-LCD-EV-Board |
| Target | esp32s3 |
| Generated | 2026-12-19 04:16 UTC |
| Analysed files | 19 |
| Diagrams reviewed | not yet |
| Requirements workbook | none linked |
| Status | Generated from the as-built project |

> Generation rule: unresolved implementation details are surfaced as editable parameters or design decisions. They are not silently converted into fixed product behavior.

## 1. Purpose and Scope

### 1.1 Source Basis

| Source | Use in this specification |
| --- | --- |
| Analysed project sources (19 files) | Primary input. Every module, task flow, pin binding and partition in this document is read from these files. |
| PIR revision 4663e518a791ea40e40e107519ac7502 | The exact analysis this document describes. Regenerating after a source change produces a different revision. |
| Board record ESP32-S3-LCD-EV-Board | Board-level resolution of pin names, peripherals and connectors. |
| Target esp32s3 | Device capability reference for the peripherals the firmware configures. |

### 1.2 Modelling Basis

The structure of this document follows the information content of an IEEE 1016 software design description and the viewpoint structure of ISO/IEC/IEEE 42010. Interaction diagrams use UML sequence notation. The structure is a reference template; it does not claim certification to those standards.

### 1.4 Analysed Source Inventory

| File | Module | Module kind | Facts read from this file |
| --- | --- | --- | --- |
| CMakeLists.txt | — | — | read; no facts cited from it |
| components/pm_core/include/pm_core.h | components/pm_core/include | module | read; no facts cited from it |
| components/pm_core/pm_api.c | components/pm_core | module | read; no facts cited from it |
| components/pm_core/pm_core.c | components/pm_core | module | read; no facts cited from it |
| components/pm_core/pm_internal.h | components/pm_core | module | 1 include dependency(ies) |
| components/pm_core/pm_json.c | components/pm_core | module | read; no facts cited from it |
| main/CMakeLists.txt | — | — | read; no facts cited from it |
| main/app.h | main | entrypoint | 1 include dependency(ies) |
| main/hal_esp.c | main | entrypoint | 2 topology element(s) |
| main/lcd.c | main | entrypoint | 5 topology element(s); 29 control-flow step(s) |
| main/lcd_font.h | main | entrypoint | read; no facts cited from it |
| main/lcd_screen.c | main | entrypoint | read; no facts cited from it |
| main/lcd_screen.h | main | entrypoint | read; no facts cited from it |
| main/main.c | main | entrypoint | 3 topology element(s); 15 control-flow step(s) |
| main/net.c | main | entrypoint | 2 topology element(s) |
| main/pins.h | main | entrypoint | read; no facts cited from it |
| main/web.c | main | entrypoint | 1 topology element(s) |
| sdkconfig | — | — | read; no facts cited from it |
| sdkconfig.defaults | — | — | read; no facts cited from it |

## 2. System Context and Wiring Topology

> The diagrams in this document have not been marked reviewed in the Firmware Topology panel. They describe the analysed project as it stands; review them there before treating this document as approved.

**Figure 1.** Wiring and external connectivity topology.

```mermaid
flowchart LR
    boot(["Boot / app_main"])
    gpio_output_12["GPIO Output #40;GPIO 12#41;<br/>pin=12"]
    gpio_output_41["GPIO Output #40;GPIO 41#41;<br/>pin=41"]
    gpio_output_42["GPIO Output #40;GPIO 42#41;<br/>pin=42"]
    lcd("Task lcd")
    machine("Task machine")
    pwm_output["PWM Output"]
    timer_node["Timer"]
    spi_device["SPI Device"]
    storage_manager["Storage Manager"]
    wifi["WiFi"]
    event_handler["Event Handler"]
    mqtt["MQTT"]
    boot -->|spawns| lcd
    boot -->|spawns| machine
    lcd -->|drives| gpio_output_41
    lcd -->|drives| gpio_output_42
    lcd -->|drives| gpio_output_12
    boot -->|initializes| pwm_output
    boot -->|initializes| timer_node
    boot -->|initializes| spi_device
    boot -->|initializes| storage_manager
    boot -->|starts| wifi
    boot -->|initializes| event_handler
    boot -->|starts| mqtt
    machine -->|drives| pwm_output
    machine -->|drives| timer_node
    lcd -->|drives| spi_device
    machine -->|publishes| storage_manager
    wifi -->|binds| event_handler
    wifi -->|depends_on| timer_node
    lcd -->|reads| wifi
```

### 2.1 Wiring Control Table

| Connection | Baseline | Editability | Verification |
| --- | --- | --- | --- |
| GPIO Output (GPIO 12) | GPIO 12 | User — editable in the node inspector | Pin exists on the target and is drive-capable. |
| GPIO Output (GPIO 41) | GPIO 41 | User — editable in the node inspector | Pin exists on the target and is drive-capable. |
| GPIO Output (GPIO 42) | GPIO 42 | User — editable in the node inspector | Pin exists on the target and is drive-capable. |
| MQTT (mqtt) | /* | User — editable in the node inspector | Endpoint reachable from the deployment network. |
| WiFi (wifi) | WIFI | User — editable in the node inspector | Endpoint reachable from the deployment network. |

### 2.2 Dynamic Design Parameters

| Parameter group | Resolved baseline | Still requires decision |
| --- | --- | --- |
| Peripherals | 5 peripheral(s): GPIO Output (GPIO 12), GPIO Output (GPIO 41), GPIO Output (GPIO 42), PWM Output, SPI Device; buses: spi, pwm | gpio_indirect (main/hal_esp.c:117) gpio_indirect (main/hal_esp.c:205) gpio_indirect (main/lcd.c:31) |
| Runtime | 2 task(s): lcd_task (aperiodic), machine_task (aperiodic) |  |
| Network | Transports: mqtt, wifi |  |

### 2.3 Peripheral and Interface Configuration

| Element | Type | Configured values | Source |
| --- | --- | --- | --- |
| Boot / app_main | system_init | target = esp32s3 | main/main.c |
| GPIO Output (GPIO 12) | gpio_output | pin = 12 | main/lcd.c |
| GPIO Output (GPIO 41) | gpio_output | pin = 41 | main/lcd.c |
| GPIO Output (GPIO 42) | gpio_output | pin = 42 | main/lcd.c |
| Task lcd | rtos_task | period_ms = 0.0; priority = 2; stack_size = 4096; task_name = lcd | main/lcd.c |
| Task machine | rtos_task | period_ms = 0.0; priority = 6; stack_size = 4096; task_name = machine | main/main.c |
| PWM Output | pwm_output | frequency_hz = 5000; resolution_bits = 13 | main/hal_esp.c |
| Timer | timer_node | auto_reload = true; period_ms = 1000.0; timer_name = periodic_timer | main/hal_esp.c |
| Storage Manager | storage_manager | backend = nvs; namespace = app | main/main.c |
| WiFi | wifi_manager | mode = station | main/net.c |
| Event Handler | event_handler | event_id = -1 | main/net.c |
| MQTT | mqtt_client | broker_url = /*; qos = 0 | main/web.c |

## 3. High-Level Design (HLD)

**Figure 2.** High-level layered firmware architecture and dependency direction.

```mermaid
flowchart TD
  subgraph Bringup_and_machine_logic
    boot["Firmware startup<br/>main/main.c"]
    machine["Machine tick task<br/>main/main.c: machine_task"]
    core["PickMate machine logic<br/>components/pm_core/pm_core.c"]
    hal["ESP hardware adapter<br/>main/hal_esp.c"]
  end

  subgraph Motion_and_indication_hardware
    steppers["Stepper coil outputs<br/>Drum 13,14,15,16#59; strip 9,8,7,6#59; belt 2,1,4,5"]
    ir["Exit IR sensors<br/>IR 1 GPIO 17#59; IR 2 GPIO 18"]
    ledc["Servo PWM output<br/>LEDC channel 0, GPIO 10"]
    servo["MG90S bay-position servo<br/>signal GPIO 10"]
    rgb["On-board NeoPixel<br/>RMT data GPIO 33"]
  end

  subgraph LCD_display_path
    lcd_task["LCD snapshot task<br/>main/lcd.c"]
    screen["LCD framebuffer renderer<br/>main/lcd_screen.c"]
    spi["SPI2 display bus<br/>SCK 35, MOSI 36, CS 21"]
    lcd_ctrl["LCD control outputs<br/>DC 12, backlight 41, reset 42"]
    panel["ST7735 LCD panel<br/>160 x 80"]
  end

  subgraph Board_network_and_HTTP_service
    wifi["Wi-Fi AP plus optional station<br/>main/net.c"]
    radio["ESP Wi-Fi interfaces<br/>AP and STA"]
    web["HTTP server and API<br/>main/web.c"]
    client["HTTP client<br/>board-served web assets and API"]
  end

  subgraph Persistent_state
    nvs["NVS state storage<br/>namespace pickmate, key state_v6"]
  end

  boot -->|pm_init and hal_esp_init| hal
  boot -->|pm_init| core
  boot -->|xTaskCreate machine_task| machine
  machine -->|pm_tick| core
  machine -->|hal_esp_sync_config| hal
  core -->|pm_hal_t callbacks| hal
  hal -->|gpio_set_level coil patterns| steppers
  ir -->|GPIO input and interrupt edges| hal
  hal -->|LEDC duty and update| ledc
  ledc -->|50 Hz PWM signal| servo
  hal -->|RMT transmit| rgb

  boot -->|lcd_start| lcd_task
  lcd_task -->|core_lock snapshot and pm_status| core
  lcd_task -->|net_where| wifi
  lcd_task -->|lcd_screen_draw| screen
  screen -->|RGB565 framebuffer| lcd_task
  lcd_task -->|spi_device_transmit| spi
  spi -->|SPI transactions| panel
  lcd_task -->|gpio_set_level DC, reset and backlight| lcd_ctrl
  lcd_ctrl -->|LCD control signals| panel

  boot -->|net_start| wifi
  wifi -->|esp_wifi APSTA configuration| radio
  boot -->|web_start| web
  client -->|HTTP requests and responses over Wi-Fi| web
  web -->|pm_api under core_lock| core
  wifi -->|pm_set_net| core

  boot -->|load_store and save_store| nvs
  machine -->|pm_export after dirty-state debounce| core
  machine -->|save_store| nvs
```

### 3.1 Architectural Layers

| Layer | Source modules | Runtime and hardware elements |
| --- | --- | --- |
| Application | main | Task lcd, Task machine, Timer, Event Handler, WiFi, MQTT |
| Platform and drivers | — | GPIO Output (GPIO 12), GPIO Output (GPIO 41), GPIO Output (GPIO 42), PWM Output, SPI Device |
| Configuration and support | — | Boot / app_main, Storage Manager |

### 3.2 Runtime Task Model

| Task | Nominal trigger | Owns / calls | Blocking policy |
| --- | --- | --- | --- |
| lcd (lcd_task) | Event driven; no period established | ESP_LOGW(TAG), hal_esp_init_view(), hal_esp_exit_counts(now.exit_count), gpio_set_level(PIN_LCD_BL) | Decision Required — priority and stack size are not established by static analysis |
| machine (machine_task) | Event driven; no period established | hal_esp_sync_config() | Decision Required — priority and stack size are not established by static analysis |

### 3.4 Build Components

| Component | Path | Requires | Source files |
| --- | --- | --- | --- |
| main | main/CMakeLists.txt | pm_core, esp_driver_gpio, esp_driver_ledc, esp_driver_rmt, esp_driver_spi, esp_timer, esp_wifi, esp_netif, esp_event, nvs_flash, esp_http_server | — |

## 4. Low-Level Design (LLD)

**Figure 3.** Low-level module contracts and runtime control flow.

```mermaid
flowchart TD
  subgraph Startup
    start["Initialize NVS and load saved state<br/>main/main.c: app_main"]
    init_hal["Configure GPIO, LEDC, RMT and IR inputs<br/>main/hal_esp.c: hal_esp_init"]
    init_core["Initialize PickMate core with saved state<br/>main/main.c: app_main"]
    start_services["Start machine, Wi-Fi, HTTP and LCD services<br/>main/main.c: app_main"]
    start --> init_hal --> init_core --> start_services
  end

  subgraph Machine_task
    tick["Run one machine update and sync hardware settings<br/>main/main.c: machine_task"]
    dirty{"Core state dirty? — main/main.c: machine_task"}
    debounce{"Dirty state quiet for over 3000 ms? — main/main.c: machine_task"}
    export["Export persistent state<br/>pm_export in main/main.c"]
    save["Write state_v6 blob to NVS<br/>save_store in main/main.c"]
    wait_machine["Wait until next task tick<br/>5 ms in main/main.c"]
    tick --> dirty
    dirty -->|no| wait_machine
    dirty -->|yes| debounce
    debounce -->|no| wait_machine
    debounce -->|yes| export --> save --> wait_machine
    wait_machine -->|period_ms=5| tick
  end

  subgraph LCD_task
    lcd_init{"Framebuffer allocation and panel setup succeeded? — main/lcd.c: lcd_task"}
    lcd_stop["Log warning and delete LCD task<br/>main/lcd.c: lcd_task"]
    snapshot["Read core status and network address<br/>main/lcd.c: lcd_task"]
    changed{"First frame or view changed? — main/lcd.c: lcd_task"}
    render["Draw the current LCD view<br/>lcd_screen_draw in main/lcd.c"]
    transfer["Send framebuffer over SPI and light backlight<br/>show in main/lcd.c"]
    lcd_wait["Wait before the next display snapshot<br/>150 ms in main/lcd.c"]
    lcd_init -->|no| lcd_stop
    lcd_init -->|yes| snapshot --> changed
    changed -->|yes| render --> transfer --> lcd_wait
    changed -->|no| lcd_wait
    lcd_wait -->|period_ms=150| snapshot
  end

  start_services --> tick
  start_services --> lcd_init
```

**Figure 4.** Peripheral service state machine for initialisation, fault containment and controlled recovery.

```mermaid
flowchart LR
    state_entry(("lcd_task entry<br/>start of cycle"))
    state_f1("Task lcd_task<br/>main/lcd.c:72")
    state_f2("heap_caps_malloc#40;LCD_W * LCD_H * 2#41;<br/>main/lcd.c:74")
    state_f3{"#40;!fb #124;#124; !panel_init#40;#41;#41; — main/lcd.c:75"}
    state_f4(("ESP_LOGW#40;TAG#41;<br/>main/lcd.c:75"))
    state_f5("vTaskDelete#40;NULL#41;<br/>main/lcd.c:75")
    state_f6("Loop forever<br/>main/lcd.c:78")
    state_f7("memset#40;&now#41;<br/>main/lcd.c:79")
    state_f8("core_lock#40;#41;<br/>main/lcd.c:80")
    state_f9("pm_status#40;&now.st#41;<br/>main/lcd.c:81")
    state_f10("hal_esp_init_view#40;#41;<br/>main/lcd.c:83")
    state_f11("Loop while axis #lt; 3<br/>main/lcd.c:84")
    state_f12("stepper_busy#40;axis#41;<br/>main/lcd.c:84")
    state_f13("ir_level#40;PM_IR_1#41;<br/>main/lcd.c:85")
    state_f14("ir_level#40;PM_IR_2#41;<br/>main/lcd.c:86")
    state_f15("hal_esp_exit_counts#40;now.exit_count#41;<br/>main/lcd.c:87")
    state_f16("strlcpy#40;now.loaded#41;<br/>main/lcd.c:88")
    state_f17("pm_loaded#40;#41;<br/>main/lcd.c:88")
    state_f18("pm_config#40;#41;<br/>main/lcd.c:89")
    state_f19("pm_hist_at#40;0#41;<br/>main/lcd.c:90")
    state_f20{"#40;h#41; — main/lcd.c:91"}
    state_f21("core_unlock#40;#41;<br/>main/lcd.c:92")
    state_f22("net_where#40;now.ssid#41;<br/>main/lcd.c:94")
    state_f23{"#40;first #124;#124; memcmp#40;&now, &shown, sizeof n… — main/lcd.c:95"}
    state_f24("lcd_screen_diagnostic#40;fb#41;<br/>main/lcd.c:97")
    state_f25("lcd_screen_draw#40;fb#41;<br/>main/lcd.c:99")
    state_f26("show#40;fb#41;<br/>main/lcd.c:101")
    state_f27{"#40;first#41; — main/lcd.c:103"}
    state_f28("gpio_set_level#40;PIN_LCD_BL#41;<br/>main/lcd.c:103")
    state_f29("vTaskDelay#40;pdMS_TO_TICKS#40;150#41;#41;<br/>main/lcd.c:105")
    state_entry --> state_f1
    state_f1 --> state_f2
    state_f2 --> state_f3
    state_f3 -->|yes| state_f4
    state_f4 --> state_f5
    state_f5 --> state_f6
    state_f6 --> state_f7
    state_f7 --> state_f8
    state_f8 --> state_f9
    state_f9 --> state_f10
    state_f10 --> state_f11
    state_f11 --> state_f12
    state_f12 --> state_f13
    state_f13 --> state_f14
    state_f14 --> state_f15
    state_f15 --> state_f16
    state_f16 --> state_f17
    state_f17 --> state_f18
    state_f18 --> state_f19
    state_f19 --> state_f20
    state_f20 --> state_f21
    state_f21 --> state_f22
    state_f22 --> state_f23
    state_f23 -->|yes| state_f24
    state_f24 --> state_f25
    state_f25 --> state_f26
    state_f26 --> state_f27
    state_f27 -->|yes| state_f28
    state_f28 --> state_f29
    state_f29 -.->|next cycle| state_entry
```

### 4.1 Module Contracts

| Module | Kind | Files | Depends on | Trace |
| --- | --- | --- | --- | --- |
| components/pm_core | module | 4 | components_pm_core_include | components/pm_core/pm_internal.h:3 |
| components/pm_core/include | module | 1 | — | components/pm_core/include |
| main | entrypoint | 10 | components_pm_core_include | main/app.h:3 |

### 4.3 Failure Handling

| Condition | Handling | Trace |
| --- | --- | --- |
| (!fb \|\| !panel_init()) | Branches the cycle of lcd_task. | main/lcd.c:75 |
| ESP_LOGW(TAG) | Error path of lcd_task. | main/lcd.c:75 |
| (h) | Branches the cycle of lcd_task. | main/lcd.c:91 |
| (first \|\| memcmp(&now, &shown, sizeof n… | Branches the cycle of lcd_task. | main/lcd.c:95 |
| (first) | Branches the cycle of lcd_task. | main/lcd.c:103 |
| (pm_dirty()) | Branches the cycle of machine_task. | main/main.c:70 |
| (!dirty_since) | Branches the cycle of machine_task. | main/main.c:73 |
| (now - dirty_since > 3000) | Branches the cycle of machine_task. | main/main.c:74 |
| (save) | Branches the cycle of machine_task. | main/main.c:77 |

### 4.4 Include Dependencies

| From | To | Via | Symbol | Trace |
| --- | --- | --- | --- | --- |
| components/pm_core | components/pm_core/include | include | pm_core.h | components/pm_core/pm_internal.h:3 |
| main | components/pm_core/include | include | pm_core.h | main/app.h:3 |

## 5. Sequence Diagrams

**Figure 5.** Startup and initialisation sequence.

```mermaid
sequenceDiagram
    autonumber
    participant boot as Boot / app_main
    participant gpio_output_12 as GPIO Output (GPIO 12)
    participant gpio_output_41 as GPIO Output (GPIO 41)
    participant gpio_output_42 as GPIO Output (GPIO 42)
    participant pwm_output as PWM Output
    participant spi_device as SPI Device
    participant lcd
    participant machine
    boot->>gpio_output_12: configure pin=12
    gpio_output_12-->boot: ready or error
    boot->>gpio_output_41: configure pin=41
    gpio_output_41-->boot: ready or error
    boot->>gpio_output_42: configure pin=42
    gpio_output_42-->boot: ready or error
    boot->>pwm_output: configure pwm_output
    pwm_output-->boot: ready or error
    boot->>spi_device: configure spi_device
    spi_device-->boot: ready or error
    boot->>lcd: start lcd_task
    boot->>machine: start machine_task
```

**Figure 6.** Normal acquisition, processing and output sequence.

```mermaid
sequenceDiagram
  participant Boot as app_main
  participant NVS as NVS
  participant HAL as hal_esp
  participant Core as pm_core
  participant Machine as machine_task
  participant Motors as Stepper outputs
  participant Sensors as IR 1 and IR 2
  participant Servo as LEDC servo output
  participant Net as Wi-Fi AP and STA
  participant Web as HTTP server and API
  participant LCD as lcd_task
  participant Screen as LCD renderer
  participant SPI as SPI2 and ST7735 panel

  Boot->>NVS: nvs_flash_init and load_store state_v6
  Boot->>HAL: hal_esp_init configures GPIO, LEDC, RMT and IR
  Boot->>Core: pm_init with HAL and saved state
  Boot->>Machine: xTaskCreate machine_task
  Boot->>Net: net_start configures APSTA and publishes network state
  Boot->>Web: web_start registers API and asset routes
  Boot->>LCD: lcd_start creates lcd_task
  loop Every 5 ms
    Machine->>Core: pm_tick
    Core->>HAL: stepper, servo and sensor HAL callbacks as machine state requires
    HAL->>Motors: gpio_set_level step coil patterns
    Sensors-->>HAL: GPIO interrupt updates and IR levels
    HAL-->>Core: IR counts, levels and stepper busy state
    Core-->>Machine: updated machine state
    Machine->>HAL: hal_esp_sync_config
    alt Core state is dirty and quiet for over 3000 ms
      Machine->>Core: pm_export
      Machine->>NVS: save_store writes state_v6
    else State is clean or debounce has not elapsed
      Machine->>Machine: Continue without flash write
    end
  end
  loop Every 150 ms
    LCD->>Core: Lock and read pm_status, motor and IR snapshot
    LCD->>Net: net_where for displayed SSID and IP
    LCD->>Screen: lcd_screen_draw when first frame or view changes
    opt Frame needs transfer
      Screen-->>LCD: RGB565 framebuffer
      LCD->>SPI: spi_device_transmit commands and pixel rows
      SPI->>SPI: Update ST7735 panel over SPI2
    end
  end
  Web->>Core: pm_api for core-backed HTTP API requests
```

**Figure 7.** Fault detection and controlled recovery sequence.

*Not drawn — a fault recovery sequence needs both a task flow with an error path and a diagnostics or logging sink to report it to. This project does not have both.*

**Figure 8.** Validated and atomic configuration update sequence.

```mermaid
sequenceDiagram
    autonumber
    actor client as Operator
    participant config_service as Storage Manager
    participant consumers as Configured consumers
    client->>config_service: proposed configuration set
    alt every value within bounds
        config_service->>consumers: apply as one coherent set
        config_service-->client: accepted
    else any value invalid
        config_service-->client: rejected#59; previous configuration kept
    end
```

**Figure 9.** Secure firmware download, verification, staging and activation sequence.

*Not drawn — no firmware update surface was found: no OTA or update node, and no OTA partition.*

## 6. Security and Update Design

### 6.1 Security and Update Surface

| Surface | Found in the analysed project | Consequence for this design |
| --- | --- | --- |
| Update slot | No OTA partition among the 0 declared | The image can only be replaced over the wire by re-flashing. |
| Update service | No OTA or update element in the topology | Figure 9 is not drawn; there is no update flow to verify. |
| MQTT transport | /* | The endpoint is plaintext, so payloads and any credentials carried in them are readable on the deployment network. |
| WiFi transport | Configured, but no endpoint URL was resolved | Transport security cannot be read from the sources; confirm it against the deployment configuration. |
| Secure boot and flash encryption | Not visible to static source analysis | Confirm against the build configuration; this document cannot establish either. |

## 7. Timing and Resource Budget

| Budget item | Requirement / baseline | Design status | Closure evidence |
| --- | --- | --- | --- |
| Task priorities and stack sizes | Not established by static analysis | Decision Required | Scheduler configuration review plus stack high-water measurement. |
| Flash, RAM and CPU headroom | Not established by static analysis | Decision Required | Map file plus runtime resource measurement. |

## 8. Design Decision Register

| ID | Decision | Status | Resolution path |
| --- | --- | --- | --- |
| DD-001 | gpio_indirect (main/hal_esp.c:117) | Open | Resolve in the source, then re-analyse. |
| DD-002 | gpio_indirect (main/hal_esp.c:205) | Open | Resolve in the source, then re-analyse. |
| DD-003 | gpio_indirect (main/lcd.c:31) | Open | Resolve in the source, then re-analyse. |

## 9. Requirement-to-Design Traceability

> This project has neither a frozen specification nor a linked requirements workbook, so no requirement can be traced to a design element here. Freeze a specification from the Req. panel, or link a workbook from the project picker, to populate this section.

## 10. References

| Reference | Purpose |
| --- | --- |
| Board record ESP32-S3-LCD-EV-Board | Connector, pin and peripheral routing reference. |
| esp32s3 device documentation | Peripheral capability and electrical reference. |
| Project sources at revision 4663e518a791ea40e40e107519ac7502 | The implementation this document describes. |

## 11. Consolidated Design Summary

### 11.1 The Design at a Glance

| Aspect | As built at this revision |
| --- | --- |
| Target | esp32s3 on board ESP32-S3-LCD-EV-Board |
| Analysed sources | 19 file(s) across 3 module(s) and 1 build component(s) |
| Topology | 13 element(s) and 19 connection(s), of which 19 are evidenced in source |
| Peripherals | GPIO Output (GPIO 12), GPIO Output (GPIO 41), GPIO Output (GPIO 42), PWM Output, SPI Device over spi, pwm |
| Runtime | lcd_task (aperiodic); machine_task (aperiodic) |
| Network | mqtt to /*; wifi |
| Storage | No partition table was read |
| Figures | 7 of 9 drawn; the remaining 2 state why they are not |
| Open design decisions | 3 listed in §8 |
| Requirement traceability | No frozen specification or workbook, so nothing is traced |
| Diagram review | Not yet marked reviewed; the figures describe the project as analysed |
| Analysis provenance | pir_maker-static-0.15.1 in hybrid_refine mode with model local_openai_proxy/gpt-6-luna; validation reports 0 error(s) and 0 warning(s) |

## 12. Appendix A — Term, API and Symbol Index

> Every term below is a name the body of this document uses, resolved against the 292 name(s) indexed from the 19 analysed source file(s). 41 term(s) are listed; 119 name-like token(s) in the document resolved to no recorded location and are omitted rather than listed without one.

| Term | Kind | Defined or referenced at | Where it appears in this document |
| --- | --- | --- | --- |
| ESP_LOGW | external API | main/lcd.c:75 | §3, §4; figure 4 |
| LCD_H | macro | main/lcd_screen.h:7 | figure 4 |
| LCD_W | macro | main/lcd_screen.h:6 | figure 4 |
| PIN_LCD_BL | macro | main/pins.h:44 | §3; figure 4 |
| app_main | function | main/main.c:82 | §2, §3; figure 1, 3, 5, 6 |
| core_lock | variable | main/app.h:7 | figure 2, 4 |
| core_unlock | variable | main/app.h:8 | figure 4 |
| gpio_set_level | external API | main/hal_esp.c:33 | §3; figure 2, 4, 6 |
| hal_esp_exit_counts | variable | main/app.h:12 | §3; figure 4 |
| hal_esp_init | variable | main/app.h:11 | figure 2, 3, 6 |
| hal_esp_init_view | variable | main/app.h:13 | §3; figure 4 |
| hal_esp_sync_config | variable | main/app.h:14 | §3; figure 2, 6 |
| heap_caps_malloc | external API | main/lcd.c:74 | figure 4 |
| lcd_screen_diagnostic | function | main/lcd_screen.c:53 | figure 4 |
| lcd_screen_draw | function | main/lcd_screen.c:77 | figure 2, 3, 4, 6 |
| lcd_start | variable | main/app.h:24 | figure 2, 6 |
| lcd_task | function | main/lcd.c:72 | §2, §3, §4, §11; figure 2, 3, 4, 5, 6 |
| load_store | function | main/main.c:21 | figure 2, 6 |
| machine_task | function | main/main.c:61 | §2, §3, §4, §11; figure 2, 3, 5, 6 |
| net_start | variable | main/app.h:17 | figure 2, 6 |
| net_where | variable | main/app.h:21 | figure 2, 4, 6 |
| nvs_flash_init | external API | main/main.c:83 | figure 6 |
| panel_init | function | main/lcd.c:26 | §4; figure 4 |
| pdMS_TO_TICKS | external API | main/lcd.c:34 | figure 4 |
| pm_api | function | components/pm_core/pm_api.c:154 | §1; figure 2, 6 |
| pm_config | function | components/pm_core/pm_core.c:607 | figure 4 |
| pm_dirty | function | components/pm_core/pm_core.c:569 | §4 |
| pm_export | function | components/pm_core/pm_core.c:571 | figure 2, 3, 6 |
| pm_hal_t | type | components/pm_core/include/pm_core.h:33 | figure 2 |
| pm_hist_at | function | components/pm_core/pm_core.c:611 | figure 4 |
| pm_init | function | components/pm_core/pm_core.c:531 | figure 2, 6 |
| pm_loaded | function | components/pm_core/pm_core.c:608 | figure 4 |
| pm_set_net | function | components/pm_core/pm_core.c:587 | figure 2 |
| pm_status | function | components/pm_core/pm_core.c:592 | figure 2, 4, 6 |
| pm_tick | function | components/pm_core/pm_core.c:243 | figure 2, 6 |
| save_store | function | main/main.c:54 | figure 2, 3, 6 |
| spi_device_transmit | external API | main/lcd.c:22 | figure 2, 6 |
| vTaskDelay | external API | main/lcd.c:34 | figure 4 |
| vTaskDelete | external API | main/lcd.c:75 | figure 4 |
| web_start | variable | main/app.h:27 | figure 2, 6 |
| xTaskCreate | external API | main/lcd.c:109 | figure 2, 6 |

