// SPDX-License-Identifier: LGPL-3.0-or-later
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "rid_frames.h"

typedef struct { ODID_BasicID_data id; uint8_t mac[6]; int rssi, source; } report_t;
static QueueHandle_t reports;
static atomic_uint wifi_frames, ble_adverts, ids, dropped;
static atomic_bool ble_running;

static void enqueue(const ODID_BasicID_data *id, const uint8_t mac[6], int rssi, int source) {
    report_t r = {.id = *id, .rssi = rssi, .source = source};
    memcpy(r.mac, mac, 6);
    if (xQueueSend(reports, &r, 0) == pdTRUE) atomic_fetch_add(&ids, 1);
    else atomic_fetch_add(&dropped, 1);
}
static void wifi_rx(void *buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) return;
    const wifi_promiscuous_pkt_t *p = buf;
    atomic_fetch_add(&wifi_frames, 1);
    // sig_len includes the four-byte FCS. Never inspect it as an information element.
    if (p->rx_ctrl.sig_len >= 4) rid_wifi(p->payload, p->rx_ctrl.sig_len - 4, p->rx_ctrl.rssi, enqueue);
}
static void gap(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
    if (event == ESP_GAP_BLE_SET_EXT_SCAN_PARAMS_COMPLETE_EVT) {
        if (param->set_ext_scan_params.status == ESP_BT_STATUS_SUCCESS)
            ESP_ERROR_CHECK(esp_ble_gap_start_ext_scan(0, 0));
    } else if (event == ESP_GAP_BLE_EXT_SCAN_START_COMPLETE_EVT) {
        atomic_store(&ble_running, param->ext_scan_start.status == ESP_BT_STATUS_SUCCESS);
    } else if (event == ESP_GAP_BLE_EXT_SCAN_STOP_COMPLETE_EVT) {
        atomic_store(&ble_running, false);
    } else if (event == ESP_GAP_BLE_EXT_ADV_REPORT_EVT) {
        const esp_ble_gap_ext_adv_report_t *a = &param->ext_adv_report.params;
        atomic_fetch_add(&ble_adverts, 1);
        // Fragmented/truncated reports must never become partially decoded IDs.
        if (a->data_status == 0 && a->adv_data_len <= sizeof(a->adv_data))
            rid_ble(a->adv_data, a->adv_data_len, a->addr, a->rssi, enqueue);
    }
}
static bool format_id(const ODID_BasicID_data *id, char output[121]) {
    const uint8_t *bytes = (const uint8_t *)id->UASID;
    size_t n = 0;
    if (id->IDType == 1 || id->IDType == 2) {
        for (size_t i = 0; i < 20 && bytes[i]; ++i) {
            if (bytes[i] < 32 || bytes[i] > 126) return false;
            if (bytes[i] == '"' || bytes[i] == '\\') output[n++] = '\\';
            output[n++] = bytes[i];
        }
    } else {
        size_t count = id->IDType == 3 ? 16 : 20;
        static const char hex[] = "0123456789ABCDEF";
        for (size_t i = 0; i < count; ++i) { output[n++] = hex[bytes[i] >> 4]; output[n++] = hex[bytes[i] & 15]; }
    }
    output[n] = 0;
    return n > 0;
}
static void writer(void *unused) {
    (void)unused;
    int64_t last = 0;
    for (;;) {
        report_t r;
        if (xQueueReceive(reports, &r, pdMS_TO_TICKS(250)) == pdTRUE) {
            char id[121];
            if (format_id(&r.id, id)) {
                const char *src = r.source == RID_WIFI ? "wifi" : r.source == RID_NAN ? "nan" : "ble";
                printf("{\"type\":\"rid\",\"src\":\"%s\",\"mac\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"rssi\":%d,\"basic_id\":[{\"id_type\":%u,\"ua_type\":%u,\"uas_id\":\"%s\"}]}\n",
                       src, r.mac[0], r.mac[1], r.mac[2], r.mac[3], r.mac[4], r.mac[5], r.rssi,
                       (unsigned)r.id.IDType, (unsigned)r.id.UAType, id);
            }
        }
        int64_t now = esp_timer_get_time();
        if (now - last >= 5000000) {
            last = now;
            printf("{\"type\":\"status\",\"firmware\":\"QindaSDR-0.1\",\"msg\":\"Wi-Fi scanning; BLE %s\",\"up\":%" PRId64 ",\"wifi_frames\":%u,\"ble_adverts\":%u,\"ids\":%u,\"dropped\":%u}\n",
                   atomic_load(&ble_running) ? "scanning" : "not running", now / 1000000,
                   atomic_load(&wifi_frames), atomic_load(&ble_adverts), atomic_load(&ids), atomic_load(&dropped));
        }
        fflush(stdout);
    }
}
void app_main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    reports = xQueueCreate(64, sizeof(report_t));
    configASSERT(reports);
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
    wifi_country_t country = {.cc = "US", .schan = 1, .nchan = 11, .policy = WIFI_COUNTRY_POLICY_MANUAL};
    ESP_ERROR_CHECK(esp_wifi_set_country(&country));
    ESP_ERROR_CHECK(esp_wifi_start());
    wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT};
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(wifi_rx));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
    ESP_ERROR_CHECK(esp_wifi_set_channel(6, WIFI_SECOND_CHAN_NONE));
    esp_bt_controller_config_t bt = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());
    ESP_ERROR_CHECK(esp_ble_gap_register_callback(gap));
    esp_ble_ext_scan_params_t scan = {
        .own_addr_type = BLE_ADDR_TYPE_PUBLIC, .filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
        .scan_duplicate = BLE_SCAN_DUPLICATE_DISABLE,
        .cfg_mask = ESP_BLE_GAP_EXT_SCAN_CFG_UNCODE_MASK | ESP_BLE_GAP_EXT_SCAN_CFG_CODE_MASK,
        .uncoded_cfg = {.scan_type = BLE_SCAN_TYPE_PASSIVE, .scan_interval = 160, .scan_window = 80},
        .coded_cfg = {.scan_type = BLE_SCAN_TYPE_PASSIVE, .scan_interval = 160, .scan_window = 80}
    };
    ESP_ERROR_CHECK(esp_ble_gap_set_ext_scan_params(&scan));
    configASSERT(xTaskCreate(writer, "usb_reports", 6144, NULL, 2, NULL) == pdPASS);
    // Channel 6 appears twice because standard Wi-Fi NAN uses the social channel.
    const uint8_t channels[] = {6, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    for (size_t i = 0;; i = (i + 1) % sizeof(channels)) {
        ESP_ERROR_CHECK(esp_wifi_set_channel(channels[i], WIFI_SECOND_CHAN_NONE));
        vTaskDelay(pdMS_TO_TICKS(channels[i] == 6 ? 1000 : 300));
    }
}
