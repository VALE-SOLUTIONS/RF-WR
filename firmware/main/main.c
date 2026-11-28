// SPDX-License-Identifier: GPL-3.0-only
// RF-WR scanner for the XIAO ESP32-C5: passive Wi-Fi sweep of 2.4 + 5 GHz and
// Wi-Fi beacon Remote ID (ASTM F3411). One "RWR [...]" JSON line per dwell on
// the USB console; the RF-WR page reads it with Web Serial. Receive only.
#include <stdio.h>
#include <string.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DWELL_MS 50
#define MAX_RID 4

static const uint8_t channels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
    36, 40, 44, 48, 52, 56, 60, 64,
    100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165, 169, 173, 177,
};

typedef struct { uint8_t mac[6]; char uid[21]; int8_t rssi; } rid_t;

// Written by the Wi-Fi task's promiscuous callback, read and reset by the sweep task between dwells.
static volatile int8_t best_rssi;
static volatile uint32_t frames;
static rid_t rids[MAX_RID];
static volatile int n_rids;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static int mhz(int ch) { return ch <= 13 ? 2407 + 5 * ch : 5000 + 5 * ch; }

// Beacon IEs: vendor IE 221 with OUI FA:0B:BC, type 0x0D is ASTM Remote ID.
// Its payload is a counter byte then an ODID message pack (0xF?, size 25, count, messages).
static void parse_rid(const uint8_t *f, int len, int8_t rssi)
{
    for (int i = 36; i + 2 <= len;) {
        int id = f[i], l = f[i + 1];
        if (i + 2 + l > len) return;
        const uint8_t *ie = f + i + 2;
        if (id == 221 && l >= 8 && ie[0] == 0xFA && ie[1] == 0x0B && ie[2] == 0xBC && ie[3] == 0x0D) {
            char uid[21] = "";
            const uint8_t *pack = ie + 5;
            int plen = l - 5;
            if (plen >= 3 && (pack[0] >> 4) == 0xF && pack[1] == 25) {
                for (int m = 0; m < pack[2] && 3 + (m + 1) * 25 <= plen; m++) {
                    const uint8_t *msg = pack + 3 + m * 25;
                    if ((msg[0] >> 4) == 0) {  // Basic ID: bytes 2..21 are the UAS ID
                        for (int c = 0; c < 20 && msg[2 + c] >= 0x20 && msg[2 + c] < 0x7F && msg[2 + c] != '"' && msg[2 + c] != '\\'; c++)
                            uid[c] = msg[2 + c], uid[c + 1] = 0;
                        break;
                    }
                }
            }
            portENTER_CRITICAL(&lock);
            int k = 0;
            while (k < n_rids && memcmp(rids[k].mac, f + 10, 6)) k++;
            if (k < MAX_RID) {
                if (k == n_rids) { memcpy(rids[k].mac, f + 10, 6); rids[k].uid[0] = 0; rids[k].rssi = -127; n_rids++; }
                if (uid[0]) strcpy(rids[k].uid, uid);
                if (rssi > rids[k].rssi) rids[k].rssi = rssi;
            }
            portEXIT_CRITICAL(&lock);
            return;
        }
        i += 2 + l;
    }
}

static void on_frame(void *buf, wifi_promiscuous_pkt_type_t type)
{
    const wifi_promiscuous_pkt_t *p = buf;
    int8_t rssi = p->rx_ctrl.rssi;
    frames++;
    if (rssi > best_rssi) best_rssi = rssi;
    if (type == WIFI_PKT_MGMT && p->rx_ctrl.sig_len > 40 && p->payload[0] == 0x80)
        parse_rid(p->payload, p->rx_ctrl.sig_len - 4, rssi);  // sig_len includes the FCS
}

static void sweep(void *arg)
{
    for (;;) {
        for (int i = 0; i < sizeof channels; i++) {
            int ch = channels[i];
            if (esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE) != ESP_OK) continue;  // not allowed by the radio
            portENTER_CRITICAL(&lock);
            best_rssi = -127; frames = 0; n_rids = 0;
            portEXIT_CRITICAL(&lock);
            vTaskDelay(pdMS_TO_TICKS(DWELL_MS));

            portENTER_CRITICAL(&lock);
            int8_t rssi = best_rssi; uint32_t n = frames; int nr = n_rids;
            rid_t r[MAX_RID]; memcpy(r, rids, sizeof r);
            portEXIT_CRITICAL(&lock);

            char line[640];
            int o = snprintf(line, sizeof line, "RWR [");
            if (n)
                o += snprintf(line + o, sizeof line - o,
                    "{\"id\":\"wifi:%d\",\"kind\":\"unknown\",\"mhz\":%d,\"width\":20,\"dbm\":%d,\"code\":\"W%d\","
                    "\"label\":\"Wi-Fi activity\",\"confidence\":\"%lu frames in %d ms\"}",
                    ch, mhz(ch), rssi, ch, (unsigned long)n, DWELL_MS);
            for (int k = 0; k < nr; k++)
                o += snprintf(line + o, sizeof line - o,
                    "%s{\"id\":\"rid:%02x%02x%02x%02x%02x%02x\",\"kind\":\"rid\",\"mhz\":%d,\"width\":20,\"dbm\":%d,\"code\":\"R%02X\","
                    "\"label\":\"Remote ID beacon\",\"confidence\":\"Wi-Fi beacon, unauthenticated\",\"uid\":\"%s\"}",
                    o > 5 ? "," : "", r[k].mac[0], r[k].mac[1], r[k].mac[2], r[k].mac[3], r[k].mac[4], r[k].mac[5],
                    mhz(ch), r[k].rssi, r[k].mac[5], r[k].uid);
            printf("%s]\n", line);
        }
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_band_mode(WIFI_BAND_MODE_AUTO));
    wifi_promiscuous_filter_t filter = { .filter_mask = WIFI_PROMIS_FILTER_MASK_ALL };
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(on_frame));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
    esp_log_level_set("*", ESP_LOG_WARN);  // keep the console mostly RWR lines
    printf("RWR-HELLO rfwr 0.1.0 xiao-esp32c5\n");
    xTaskCreate(sweep, "sweep", 4096, NULL, 5, NULL);
}
