# RF-WR builds one thing: the headless quad firmware for ESP32-C5 boards (XIAO, NiceMCU C5 Mini).
# The other FPV Scout / ESPsoup targets were removed with the move to Rust (docs/rust-port.md).
if(NOT IDF_TARGET STREQUAL "esp32c5")
    message(FATAL_ERROR "RF-WR builds for ESP32-C5 only (XIAO ESP32-C5, NiceMCU ESP32-C5 Mini)")
endif()

option(SAMPLE_RATE_PROBE "Build volatile hardware sample-rate diagnostics (never package)" OFF)
option(FILTER_REGISTER_PROBE "Build filter register diagnostics (never package)" OFF)
option(C5_TUNE_PROBE "Build C5 tuning diagnostics (never package)" OFF)
option(SCOUT_VIDEO_PROBE "Enable wired video frame readback for bench testing" OFF)
set(probes SAMPLE_RATE_PROBE FILTER_REGISTER_PROBE C5_TUNE_PROBE SCOUT_VIDEO_PROBE)

idf_component_register(SRCS "families/c5_c6_c61/receiver.c" "common/burst_serial.c" "common/spectrum_stats.c"
                            "common/spectrum.c" "families/c5_c6_c61/composite/bench_hw.c"
    PRIV_INCLUDE_DIRS "common" "targets/esp32c5" "diagnostics"
    REQUIRES esp_phy esp_wifi nvs_flash esp_timer esp_driver_uart esp-dsp esp_driver_usb_serial_jtag
             esp_driver_tsens esp_driver_parlio esp_driver_gpio esp_driver_dma cyd_c5 bt
             esp_psram rfwr_app)   # CONFIG_SPIRAM=y: Remote ID state lives in PSRAM

# Keep the linker guard beside the backend whose SRAM aperture it protects.
target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/targets/esp32c5/sram_guard.ld")
foreach(probe IN LISTS probes)
    if(${probe})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE "${probe}=1")
    endif()
endforeach()

# Rust core (rust-scout) is linked through the rfwr_app component's staticlib (Rust app_main, std).
target_compile_definitions(${COMPONENT_LIB} PRIVATE SCOUT_RUST_CORE=1)
# The Rust archive follows libmain, so pull these in while libmain is scanned: the bench bridge, and
# rfwr_main, which the Rust app_main calls back.
target_link_options(${COMPONENT_LIB} INTERFACE "LINKER:--undefined=scout_bench_hw_open"
                    "LINKER:--undefined=rfwr_main")
