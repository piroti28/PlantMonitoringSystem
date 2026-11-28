/**
 * @file    ble_manager.c
 * @brief   BLE GATT server using NimBLE
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-28
 */

#include <stdint.h>
#include <string.h>
#include <math.h>

#include "esp_err.h"
#include "esp_log.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "host/ble_hs.h"
#include "host/util/util.h"
#include "os/os_mbuf.h"
#include "freertos/FreeRTOS.h"

#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "ble_manager.h"


static const char *TAG = "BLE_MANAGER";
static const char *DEVICE_NAME = "PlantChecker";

static uint8_t s_own_addr_type;

static void ble_start_advertising(void);
static int ble_gap_event(struct ble_gap_event *event, void *arg);

/*
 * NimBLEのBLE_UUID128_INITには、
 * UUIDをリトルエンディアン順で指定する。
 */
static const ble_uuid128_t s_service_uuid =
    BLE_UUID128_INIT(
        0xbc, 0x9a, 0x78, 0x56,
        0x34, 0x12, 0x10, 0x9e,
        0x2d, 0x4b, 0x5c, 0x6a,
        0x01, 0x00, 0x4e, 0x7b
    );

static const ble_uuid128_t s_test_uuid =
    BLE_UUID128_INIT(
        0xbc, 0x9a, 0x78, 0x56,
        0x34, 0x12, 0x10, 0x9e,
        0x2d, 0x4b, 0x5c, 0x6a,
        0x02, 0x00, 0x4e, 0x7b
    );

/* Notification用Characteristic UUID:
 * 7b4e0003-6a5c-4b2d-9e10-123456789abc
 */
static const ble_uuid128_t s_sensor_uuid =
    BLE_UUID128_INIT(
        0xbc, 0x9a, 0x78, 0x56,
        0x34, 0x12, 0x10, 0x9e,
        0x2d, 0x4b, 0x5c, 0x6a,
        0x03, 0x00, 0x4e, 0x7b
    );

static uint16_t s_sensor_val_handle;

/* 今回は同時接続するスマホを1台とする */
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_notify_enabled = false;

static portMUX_TYPE s_ble_lock = portMUX_INITIALIZER_UNLOCKED;

/**
 * @brief CharacteristicのRead要求
 */
static int ble_test_access(
    uint16_t conn_handle,
    uint16_t attr_handle,
    struct ble_gatt_access_ctxt *ctxt,
    void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    static const char value[] = "PlantChecker ready";

    int rc = os_mbuf_append(ctxt->om, value, sizeof(value) - 1);

    return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/**
 * @brief Notify専用Characteristicのアクセスコールバック
 */
static int ble_sensor_access(
    uint16_t conn_handle,
    uint16_t attr_handle,
    struct ble_gatt_access_ctxt *ctxt,
    void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)ctxt;
    (void)arg;

    /* このCharacteristicはRead/Writeを提供しない */
    return BLE_ATT_ERR_UNLIKELY;
}

/**
 * @brief Characteristic定義
 */
static const struct ble_gatt_chr_def s_characteristics[] = {
    {
        .uuid = &s_test_uuid.u,
        .access_cb = ble_test_access,
        .flags = BLE_GATT_CHR_F_READ,
    },
    {
        .uuid = &s_sensor_uuid.u,
        .access_cb = ble_sensor_access,  // 追加
        .val_handle = &s_sensor_val_handle,
        .flags = BLE_GATT_CHR_F_NOTIFY,
    },
    {0}
};

/**
 * @brief GATTサービス定義
 */
static const struct ble_gatt_svc_def s_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_service_uuid.u,
        .characteristics = s_characteristics,
    },
    {0}
};

/**
 * @brief Advertising開始
 */
static void ble_start_advertising(void)
{
    struct ble_hs_adv_fields fields = {0};

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;

    fields.name = (const uint8_t *)DEVICE_NAME;
    fields.name_len = strlen(DEVICE_NAME);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);

    if (rc != 0) {
        ESP_LOGE(TAG, "Advertising data error: %d", rc);
        return;
    }

    struct ble_gap_adv_params params = {0};

    /* 接続可能なAdvertising */
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, ble_gap_event, NULL);

    if (rc != 0) {
        ESP_LOGE(TAG, "Advertising start failed: %d", rc);
        return;
    }

    ESP_LOGI(TAG, "Advertising started: %s", DEVICE_NAME);
}

/**
 * @brief GAPイベント処理
 */
static int ble_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            portENTER_CRITICAL(&s_ble_lock);
            s_conn_handle = event->connect.conn_handle;
            s_notify_enabled = false;
            portEXIT_CRITICAL(&s_ble_lock);

            ESP_LOGI(TAG, "BLE connected, handle=%u", event->connect.conn_handle);
        } else {
            ESP_LOGW(TAG, "BLE connection failed: %d", event->connect.status);
            ble_start_advertising();
        }
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_sensor_val_handle) {

            portENTER_CRITICAL(&s_ble_lock);

            if (event->subscribe.conn_handle == s_conn_handle) {
                s_notify_enabled = event->subscribe.cur_notify != 0;
            }

            portEXIT_CRITICAL(&s_ble_lock);

            ESP_LOGI(TAG, "Notification subscription: %u", event->subscribe.cur_notify);
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        portENTER_CRITICAL(&s_ble_lock);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_notify_enabled = false;
        portEXIT_CRITICAL(&s_ble_lock);

        ESP_LOGI(TAG, "BLE disconnected, reason=%d", event->disconnect.reason);

        ble_start_advertising();
        break;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ble_start_advertising();
        break;

    default:
        break;
    }

    return 0;
}

/**
 * @brief NimBLEホスト同期完了
 */
static void ble_on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);

    if (rc != 0) {
        ESP_LOGE(TAG, "BLE address error: %d", rc);
        return;
    }

    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);

    if (rc != 0) {
        ESP_LOGE(TAG, "BLE address type error: %d", rc);
        return;
    }

    ble_start_advertising();
}

static void ble_host_task(void *param)
{
    (void)param;

    ESP_LOGI(TAG, "NimBLE host task started");

    nimble_port_run();
    nimble_port_freertos_deinit();
}

/**
 * @brief BLE初期化
 */
esp_err_t ble_manager_init(void)
{
    esp_err_t ret = nimble_port_init();

    if (ret != ESP_OK) {
        return ret;
    }

    ble_hs_cfg.sync_cb = ble_on_sync;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_svc_gap_device_name_set(DEVICE_NAME);

    if (rc != 0) {
        goto init_error;
    }

    rc = ble_gatts_count_cfg(s_services);

    if (rc != 0) {
        goto init_error;
    }

    rc = ble_gatts_add_svcs(s_services);

    if (rc != 0) {
        goto init_error;
    }

    nimble_port_freertos_init(ble_host_task);

    return ESP_OK;

init_error:
    ESP_LOGE(TAG, "GATT initialization failed: %d", rc);
    nimble_port_deinit();

    return ESP_FAIL;
}

/**
 * @brief 16-bit値をリトルエンディアンで格納
 */
static void ble_put_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value & 0xff);
    p[1] = (uint8_t)(value >> 8);
}

/**
 * @brief センサーデータをBLE Notificationで送信
 */
esp_err_t ble_manager_notify(const sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    uint16_t conn_handle;
    bool enabled;

    portENTER_CRITICAL(&s_ble_lock);
    conn_handle = s_conn_handle;
    enabled = s_notify_enabled;
    portEXIT_CRITICAL(&s_ble_lock);

    if (!enabled || conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t payload[9] = {0};

    if (data->soil_valid &&
        isfinite((double)data->soil_moisture) &&
        data->soil_moisture >= 0 &&
        data->soil_moisture <= 100) {

        payload[0] |= 0x01;

        ble_put_le16(&payload[1], (uint16_t)lroundf(data->soil_moisture));
    }

    if (data->light_valid &&
        isfinite((double)data->light) &&
        data->light >= 0 &&
        data->light <= 100) {

        payload[0] |= 0x02;

        ble_put_le16(&payload[3], (uint16_t)lroundf(data->light));
    }

    if (data->dht11_valid &&
        isfinite((double)data->temperature) &&
        isfinite((double)data->humidity) &&
        data->temperature >= -3276.8f &&
        data->temperature <= 3276.7f &&
        data->humidity >= 0 &&
        data->humidity <= 100) {

        payload[0] |= 0x04;

        int16_t temperature = (int16_t)lroundf(data->temperature * 10.0f);

        uint16_t humidity = (uint16_t)lroundf(data->humidity * 10.0f);

        ble_put_le16(&payload[5], (uint16_t)temperature);
        ble_put_le16(&payload[7], humidity);
    }

    struct os_mbuf *om = ble_hs_mbuf_from_flat(payload, sizeof(payload));

    if (om == NULL) {
        return ESP_ERR_NO_MEM;
    }

    int rc = ble_gatts_notify_custom(conn_handle, s_sensor_val_handle, om);

    /*
     * notify_custom()は成功・失敗にかかわらず
     * omの所有権を引き取るため、ここで解放しない。
     */
    if (rc != 0) {
        ESP_LOGW(TAG, "Notification failed: %d", rc);
        return ESP_FAIL;
    }

    return ESP_OK;
}