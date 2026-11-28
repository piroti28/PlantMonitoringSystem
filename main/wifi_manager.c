/**
 * @file    wifi_manager.c
 * @brief   Wi-Fi Station Manager
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-22
 */

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#include "wifi_manager.h"

/* Wi-Fi設定（動作確認用） */
/* 下記は実際のSSIDとパスワードに置き換えてください */
#define WIFI_SSID       "**SSID**"
#define WIFI_PASSWORD   "**PASSWORD**"

/* Event Group */
#define WIFI_CONNECTED_BIT BIT0

static const char *TAG = "WIFI_MANAGER";

static EventGroupHandle_t s_wifi_event_group = NULL;


/**
 * @brief Wi-Fiイベントハンドラ
 */
static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "Wi-Fi started");
        esp_err_t ret = esp_wifi_connect();

        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi connect request failed: %s", esp_err_to_name(ret));
        }
    }
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);

        ESP_LOGW(TAG, "Wi-Fi disconnected. Reconnecting...");

        esp_err_t ret = esp_wifi_connect();

        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi reconnect request failed: %s", esp_err_to_name(ret));
        }
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;

        ESP_LOGI(TAG, "Wi-Fi connected");
        ESP_LOGI(TAG, "IP Address: " IPSTR, IP2STR(&event->ip_info.ip));

        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}


/**
 * @brief Wi-Fi Station初期化
 */
esp_err_t wifi_manager_init(void)
{
    esp_err_t ret;

    /* NVS初期化 */
    ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND){
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    if (ret != ESP_OK) {
        return ret;
    }

    /* TCP/IPスタック初期化 */
    ret = esp_netif_init();

    if (ret != ESP_OK) {
        return ret;
    }

    /* イベントループ作成 */
    ret = esp_event_loop_create_default();

    if (ret != ESP_OK) {
        return ret;
    }

    /* Wi-Fi Stationインターフェース */
    esp_netif_t *sta_netif =
        esp_netif_create_default_wifi_sta();

    if (sta_netif == NULL) {
        return ESP_FAIL;
    }

    /* Wi-Fiドライバ初期化 */
    wifi_init_config_t wifi_init_cfg = WIFI_INIT_CONFIG_DEFAULT();

    ret = esp_wifi_init(&wifi_init_cfg);

    if (ret != ESP_OK) {
        return ret;
    }

    /* Event Group作成 */
    s_wifi_event_group = xEventGroupCreate();

    if (s_wifi_event_group == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* Wi-Fiイベント登録 */
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            wifi_event_handler,
            NULL
        )
    );

    /* IPイベント登録 */
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            wifi_event_handler,
            NULL
        )
    );

    /* Stationモード設定 */
    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_OPEN,
        },
    };

    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );

    /* Wi-Fi開始 */
    ESP_ERROR_CHECK(esp_wifi_start());

    return ESP_OK;
}


esp_err_t wifi_manager_wait_connected(uint32_t timeout_ms)
{
    if (s_wifi_event_group == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(timeout_ms)
    );

    if (bits & WIFI_CONNECTED_BIT) {
        return ESP_OK;
    }

    return ESP_ERR_TIMEOUT;
}