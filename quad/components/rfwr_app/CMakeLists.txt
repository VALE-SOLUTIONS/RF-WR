# RF-WR app: Rust app_main on ESP-IDF with std (esp-idf-sys), built by cargo inside idf.py.
# Adapted from esp-rs/esp-idf-template (cmake). Needs the nightly in rust-toolchain.toml with rust-src, and
# libclang for bindgen (LIBCLANG_PATH if it is not on the system path).
set(RUST_DEPS "pthread" "esp_security" "nvs_flash" "esp_timer" "esp_wifi" "esp_event" "vfs"
              "esp_driver_gpio" "esp_driver_uart" "esp_driver_usb_serial_jtag")

idf_component_register(SRCS "placeholder.c" INCLUDE_DIRS "" PRIV_REQUIRES "${RUST_DEPS}")

if(NOT CONFIG_IDF_TARGET_ESP32C5)
    message(FATAL_ERROR "rfwr_app: ESP32-C5 only")
endif()
set(RUST_TARGET "riscv32imac-esp-espidf")
# immediate-abort: a panic traps like the no_std core's did, with no formatting code. Keeps bounds-check
# calls out of the IRAM FFT and the NiceMCU BSS below the RF dump bank (sram_guard.ld).
set(ESP_RUSTFLAGS "--cfg espidf_time64 -Zunstable-options -Cpanic=immediate-abort")
if(NOT CONFIG_LIBC_NEWLIB)   # Rust std reads stat's st_mtime/st_atime, which picolibc names st_mtim
    message(FATAL_ERROR "rfwr_app: Rust std needs CONFIG_LIBC_NEWLIB=y (see sdkconfig.defaults.quad)")
endif()

idf_build_get_property(sdkconfig SDKCONFIG)
idf_build_get_property(idf_path IDF_PATH)
idf_build_get_property(build_components BUILD_COMPONENTS)

# esp-idf-sys's cmake mode never reruns its build script when sdkconfig or the component set changes,
# which would leave stale bindings and cfgs. Key the cargo target dir on both instead.
file(MD5 "${sdkconfig}" sdkconfig_md5)
string(MD5 rust_key "${sdkconfig_md5};${build_components};${RUST_DEPS}")
string(SUBSTRING "${rust_key}" 0 8 rust_key)
set(CARGO_PROJECT_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CARGO_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/target-${rust_key}")
set(RUST_STATIC_LIBRARY "${CARGO_TARGET_DIR}/${RUST_TARGET}/release/librfwr_app.a")

# esp-idf-sys binds every component in the build (its ESP_IDF_COMP_*_ENABLED switches), so bindgen
# needs all their include dirs, not only RUST_DEPS'.
set(rust_incs "")
foreach(c ${build_components})
    idf_component_get_property(lib ${c} COMPONENT_LIB)
    list(APPEND rust_incs "$<TARGET_PROPERTY:${lib},INTERFACE_INCLUDE_DIRECTORIES>")
endforeach()
string(JOIN "$<SEMICOLON>" rust_incs ${rust_incs})
set(rust_incs "$<REMOVE_DUPLICATES:${rust_incs}>")   # 6k entries before, 214 after: the env var must fit
ExternalProject_Add(
    project_rfwr_app
    PREFIX "${CARGO_PROJECT_DIR}"
    DOWNLOAD_COMMAND ""
    CONFIGURE_COMMAND ""
    USES_TERMINAL_BUILD true
    BUILD_COMMAND ${CMAKE_COMMAND} -E env
        CARGO_CMAKE_BUILD_INCLUDES=${rust_incs}
        CARGO_CMAKE_BUILD_LINK_LIBRARIES=$<TARGET_PROPERTY:${COMPONENT_LIB},LINK_LIBRARIES>
        CARGO_CMAKE_BUILD_SDKCONFIG=${sdkconfig}
        CARGO_CMAKE_BUILD_ESP_IDF=${idf_path}
        CARGO_CMAKE_BUILD_COMPILER=${CMAKE_C_COMPILER}
        RUSTFLAGS=${ESP_RUSTFLAGS}
        MCU=${CONFIG_IDF_TARGET}
        # esp-idf-sys refuses Windows OUT_DIRs over 88 chars because its own ESP-IDF build hits MAX_PATH.
        # Here idf.py builds ESP-IDF and esp-idf-sys only runs bindgen, so a warning is enough.
        ESP_IDF_PATH_ISSUES=warn
        cargo build --target ${RUST_TARGET} --target-dir ${CARGO_TARGET_DIR} --release --locked
            -Zbuild-std=std,panic_abort
    INSTALL_COMMAND ""
    BUILD_ALWAYS TRUE
    TMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/tmp"
    STAMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/stamp"
    DOWNLOAD_DIR "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCE_DIR "${CARGO_PROJECT_DIR}"
    BINARY_DIR "${CARGO_PROJECT_DIR}"
    INSTALL_DIR "${CMAKE_CURRENT_BINARY_DIR}"
    BUILD_BYPRODUCTS "${RUST_STATIC_LIBRARY}"
)

add_prebuilt_library(library_rfwr_app "${RUST_STATIC_LIBRARY}" PRIV_REQUIRES "${RUST_DEPS}")
add_dependencies(library_rfwr_app project_rfwr_app)
target_link_libraries(${COMPONENT_LIB} PRIVATE library_rfwr_app)
# app_main lives in the Rust archive; nothing else in the link references it before esp_system does.
target_link_options(${COMPONENT_LIB} INTERFACE "LINKER:--undefined=app_main")
