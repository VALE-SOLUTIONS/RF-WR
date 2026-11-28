/* SPDX-License-Identifier: GPL-3.0-or-later
 * RF-WR quad build: the FPV Scout UI runs with no display. Every drawing,
 * touch, SD and LED call is a no-op so the scan logic stays unchanged.
 */
#include "cyd_c5.h"
#include "cyd_wallpaper.h"

static uint16_t band[CYD_MAX_W * CYD_BAND_LINES];

bool cyd_landscape(void) { return false; }
void cyd_set_landscape(bool landscape) { (void)landscape; }
esp_err_t cyd_indicator_init(void) { return ESP_OK; }
void cyd_indicator_rate(unsigned hz) { (void)hz; }
void cyd_indicator_test(void) {}
esp_err_t cyd_init(void) { return ESP_OK; }
esp_err_t cyd_init_with_bus_hook(void (*setup)(void)) { (void)setup; return ESP_OK; }
void cyd_reclaim_pins(void) {}
void cyd_backlight(bool on) { (void)on; }
uint16_t *cyd_band(void) { return band; }
bool cyd_frame_ready(void) { return false; }
bool cyd_frame_begin(void) { return false; }
void cyd_frame_end(int skip_from, int skip_to) { (void)skip_from; (void)skip_to; }
void cyd_blit(int x, int y, int w, int h, const uint16_t *px) { (void)x; (void)y; (void)w; (void)h; (void)px; }
void cyd_fill(int x, int y, int w, int h, uint16_t colour) { (void)x; (void)y; (void)w; (void)h; (void)colour; }
void cyd_hline(int x, int y, int w, uint16_t colour) { (void)x; (void)y; (void)w; (void)colour; }
void cyd_vline(int x, int y, int h, uint16_t colour) { (void)x; (void)y; (void)h; (void)colour; }
int cyd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale) {
    (void)y; (void)fg; (void)bg; return x + cyd_text_width(s, scale);
}
int cyd_text_width(const char *s, int scale) { int n = 0; while (s[n]) n++; return n * 6 * scale; }
int cyd_label_width(const char *text, cyd_font_t font) { (void)font; return cyd_text_width(text, 1); }
void cyd_label(int x, int y, const char *text, uint16_t fg, uint16_t bg, cyd_font_t font) {
    (void)x; (void)y; (void)text; (void)fg; (void)bg; (void)font;
}
void cyd_label_overlay_row(uint16_t *pixels, int row_x, int row_y, int width,
                           int x, int y, const char *text, uint16_t fg, cyd_font_t font) {
    (void)pixels; (void)row_x; (void)row_y; (void)width; (void)x; (void)y; (void)text; (void)fg; (void)font;
}
bool cyd_touch_down(void) { return false; }
bool cyd_touch(int *x, int *y) { (void)x; (void)y; return false; }
void cyd_touch_calibrate(bool force) { (void)force; }
bool cyd_boot_pressed(void) { return false; }

void cyd_wallpaper_init(void) {}
void cyd_wallpaper_reload(void) {}
void cyd_wallpaper_next_file(void) {}
cyd_wallpaper_mode_t cyd_wallpaper_mode(void) { return CYD_WALLPAPER_OFF; }
void cyd_wallpaper_next_mode(void) {}
const char *cyd_wallpaper_status(void) { return "none"; }
bool cyd_wallpaper_active(void) { return false; }
bool cyd_wallpaper_update(int64_t now) { (void)now; return false; }
void cyd_wallpaper_row(uint16_t *pixels, int width, int height, int y) { (void)pixels; (void)width; (void)height; (void)y; }
esp_err_t cyd_sd_access(esp_err_t (*action)(const char *, void *), void *context) {
    (void)action; (void)context; return ESP_ERR_NOT_SUPPORTED;
}
