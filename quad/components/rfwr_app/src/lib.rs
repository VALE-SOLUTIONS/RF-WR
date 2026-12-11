// SPDX-License-Identifier: GPL-3.0-or-later
//! RF-WR firmware entry point: Rust app_main on ESP-IDF with std (esp-idf-sys). The rest of start-up and the
//! console loop are still C (`rfwr_main` in main/families/c5_c6_c61/receiver.c) and move here step by step.

use esp_idf_sys::{self as sys, esp, EspError};

// The detection core (rust_* exports called from C) comes in through this crate.
use fpv_scout_core as _;

extern "C" {
    fn rfwr_main();
}

/// nvs_flash_init, erasing and retrying on NO_FREE_PAGES / NEW_VERSION_FOUND (what the C app_main did).
fn nvs_init() -> Result<(), EspError> {
    let e = unsafe { sys::nvs_flash_init() };
    if e == sys::ESP_ERR_NVS_NO_FREE_PAGES || e == sys::ESP_ERR_NVS_NEW_VERSION_FOUND {
        esp!(unsafe { sys::nvs_flash_erase() })?;
        return esp!(unsafe { sys::nvs_flash_init() });
    }
    esp!(e)
}

#[no_mangle]
extern "C" fn app_main() {
    sys::link_patches();
    // Silence IDF logs: the USB console carries the binary protocol.
    unsafe { sys::esp_log_level_set(c"*".as_ptr(), sys::esp_log_level_t_ESP_LOG_NONE) };
    nvs_init().expect("NVS init"); // ESP_ERROR_CHECK aborted too
    unsafe { rfwr_main() }
}
