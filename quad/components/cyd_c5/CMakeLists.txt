# RF-WR quad: no LCD, touch, SD or WS2812 on the XIAO or NiceMCU; the UI runs headless against these stubs.
# The CYD LCD driver was removed with the move to Rust (docs/rust-port.md).
idf_component_register(SRCS "cyd_quad.c" INCLUDE_DIRS "include" REQUIRES esp_driver_gpio)
