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
             esp_psram)   # CONFIG_SPIRAM=y: Remote ID state lives in PSRAM

# Keep the linker guard beside the backend whose SRAM aperture it protects.
target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/targets/esp32c5/sram_guard.ld")
foreach(probe IN LISTS probes)
    if(${probe})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE "${probe}=1")
    endif()
endforeach()

# Rust core (rust-scout): detection, Remote ID and the RF-WR quad layer.
find_program(CARGO_EXECUTABLE cargo REQUIRED)
set(rust_dir "${CMAKE_CURRENT_LIST_DIR}/../rust-scout")
set(rust_out "${CMAKE_BINARY_DIR}/rust-target")
set(rust_lib "${rust_out}/riscv32imac-unknown-none-elf/release/libfpv_scout_core.a")
add_custom_command(OUTPUT "${rust_lib}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${rust_out}"
        "${CARGO_EXECUTABLE}" build --manifest-path "${rust_dir}/Cargo.toml"
        --target riscv32imac-unknown-none-elf --features device-bench --release --locked --offline
    DEPENDS "${rust_dir}/Cargo.toml" "${rust_dir}/Cargo.lock" "${rust_dir}/src/lib.rs"
            "${rust_dir}/src/composite.rs" "${rust_dir}/src/bench.rs" "${rust_dir}/src/digital.rs"
            "${rust_dir}/src/remote_id.rs" "${rust_dir}/src/rfwr.rs" "${rust_dir}/src/track.rs" "${rust_dir}/src/quad.rs" "${rust_dir}/src/video.rs" "${rust_dir}/src/rid.rs"
    VERBATIM)
add_custom_target(scout_rust_build DEPENDS "${rust_lib}")
add_dependencies(${COMPONENT_LIB} scout_rust_build)
target_compile_definitions(${COMPONENT_LIB} PRIVATE SCOUT_RUST_CORE=1)
# The Rust archive follows libmain. Include the bridge object when libmain is scanned.
target_link_options(${COMPONENT_LIB} INTERFACE "LINKER:--undefined=scout_bench_hw_open")
target_link_libraries(${COMPONENT_LIB} INTERFACE "${rust_lib}")
