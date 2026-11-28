/**
 * @file    main.c
 * @brief   Plant Monitoring System - Main Application
 *
 * @details
 * ESP32-S3を使用した植木鉢モニタリングシステムのメインアプリケーション。
 *
 * 現在の実装機能：
 *  - 土壌水分センサーによる水分量の測定
 *  - CDSセルによる周囲の明るさの測定
 *  - DHT11による温度・湿度の測定
 *  - Wi-Fi接続
 *  - HTTP Webサーバーによる測定値の提供
 *  - BLEによる無線通信
 *
 * Hardware:
 *  - MCU              : ESP32-S3
 *  - Soil Sensor      : Analog Soil Moisture Sensor
 *  - Light Sensor     : CDS Photoresistor Module
 *  - Temperature/Humidity Sensor : DHT11
 *
 * GPIO Configuration:
 *  - GPIO4 : Soil Moisture Sensor (ADC1_CH3)
 *  - GPIO5 : CDS Photoresistor   (ADC1_CH4)
 *  - GPIO6 : DHT11 Temperature/Humidity Sensor
 *
 * Development Environment:
 *  - ESP-IDF v6.1.1
 *  - Visual Studio Code
 *  - USB-JTAG Debugging
 *
 * @note
 * 今後、以下の機能を追加予定。
 *  - Webブラウザからのキャリブレーション
 *
 * @version 0.1.0
 * @date    2026-11-28
 * @author Piroft
 */
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_timer.h"

#include "dht11.h"
#include "wifi_manager.h"
#include "sensor_data.h"
#include "web_server.h"
#include "sensor_history.h"
#include "ble_manager.h"

/* ADC設定 */
#define ADC_UNIT                ADC_UNIT_1
#define SOIL_ADC_CHANNEL        ADC_CHANNEL_3  // GPIO4
#define CDS_ADC_CHANNEL         ADC_CHANNEL_4  // GPIO5
#define ADC_SAMPLE_COUNT        16

/* 土壌水分センサー */
#define SOIL_DRY_VALUE          2400
#define SOIL_WET_VALUE          1100

/* 明るさセンサー */
#define CDS_BRIGHT_VALUE        10
#define CDS_DARK_VALUE          2500

#define DHT11_GPIO GPIO_NUM_6

static const char *TAG = "PLANT_MONITOR";

/**
 * @brief ADC初期化
 * @param[out]  handle   ADCユニットハンドル
 * @return
 *  - ESP_OK                  : 正常終了
 */
static esp_err_t adc_init(adc_oneshot_unit_handle_t *handle)
{
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = ADC_UNIT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };

    ESP_RETURN_ON_ERROR(
        adc_oneshot_new_unit(&init_config, handle),
        TAG, "ADC unit initialization failed"
    );

    adc_oneshot_chan_cfg_t channel_config = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    ESP_RETURN_ON_ERROR(
        adc_oneshot_config_channel(*handle, SOIL_ADC_CHANNEL, &channel_config),
        TAG, "Soil ADC channel configuration failed"
    );

    ESP_RETURN_ON_ERROR(
        adc_oneshot_config_channel(*handle, CDS_ADC_CHANNEL, &channel_config),
        TAG, "CDS ADC channel configuration failed"
    );

    return ESP_OK;
}


/**
 * @brief ADC値を複数回取得し、平均値を算出する
 * @param[in]  handle   ADCユニットハンドル
 * @param[in]  channel  ADCチャンネル
 * @param[out] average  ADC平均値
 * @return
 *  - ESP_OK                  : 正常終了
 *  - ESP_ERR_INVALID_ARG     : 引数異常
 *  - ESP_FAIL                : ADC読み取り失敗
 */
static esp_err_t adc_read_average(adc_oneshot_unit_handle_t handle, adc_channel_t channel, int *average)
{
    int adc_sum = 0;
    int adc_count = 0;

    if (average == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* ADC値を複数回取得し、平均値を算出する */
    for (int i = 0; i < ADC_SAMPLE_COUNT; i++) {
        int sample = 0;

        esp_err_t ret = adc_oneshot_read(handle, channel, &sample);

        if (ret == ESP_OK) {
            adc_sum += sample;
            adc_count++;
        }
        else {
            ESP_LOGE(TAG, "ADC read failed: %s", esp_err_to_name(ret));
        }
    }

    if (adc_count == 0){
        return ESP_FAIL;
    }

    *average = adc_sum / adc_count;

    return ESP_OK;
}


 /**
 * @brief パーセンテージ変換（共通処理）
 * @param[in]  zero_value   : 0%になるADC値
 * @param[in]  hundred_value: 100%になるADC値
 * @return
 *  - 0              : 引数異常（0固定）
 *  - percentage     : 計算されたパーセンテージ値
 */
static int convert_to_percentage(int adc_raw, int zero_value, int hundred_value)
{
    int percentage;

    if (zero_value == hundred_value) {
        return 0;
    }

    /* パーセンテージを計算 */
    percentage = (adc_raw - zero_value) * 100 / (hundred_value - zero_value);

    /* パーセンテージの範囲を0〜100に制限 */
    if (percentage < 0) {
        percentage = 0;
    }

    if (percentage > 100) {
        percentage = 100;
    }

    return percentage;
}


 /**
 * @brief 土壌水分センサー読み取り
 * @param[in]  handle   : ADCユニットハンドル
 * @param[out]  adc_raw   : ADC生値
 * @param[out]  moisture_percentage: 水分量パーセンテージ
 * @return
 *  - ESP_OK        : 正常終了
 *  - ESP_OK以外    : エラーコード
 *  - ESP_ERR_INVALID_ARG : 引数異常
 */
static esp_err_t soil_sensor_read(adc_oneshot_unit_handle_t handle, int *adc_raw, int *moisture_percentage)
{
    if (adc_raw == NULL || moisture_percentage == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = adc_read_average(handle, SOIL_ADC_CHANNEL, adc_raw);

    if (ret != ESP_OK) {
        return ret;
    }

    *moisture_percentage = convert_to_percentage(*adc_raw, SOIL_DRY_VALUE, SOIL_WET_VALUE);

    return ESP_OK;
}


 /**
 * @brief CDS照度センサー読み取り
 * @param[in]  handle   : ADCユニットハンドル
 * @param[out]  adc_raw   : ADC生値
 * @param[out]  light_percentage: 照度パーセンテージ
 * @return
 *  - ESP_OK        : 正常終了
 *  - ESP_OK以外    : エラーコード
 *  - ESP_ERR_INVALID_ARG : 引数異常
 */
static esp_err_t cds_sensor_read(adc_oneshot_unit_handle_t handle, int *adc_raw,int *light_percentage)
{
    if (adc_raw == NULL || light_percentage == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = adc_read_average(handle, CDS_ADC_CHANNEL, adc_raw);

    if (ret != ESP_OK) {
        return ret;
    }

    *light_percentage = convert_to_percentage(*adc_raw, CDS_DARK_VALUE, CDS_BRIGHT_VALUE);

    return ESP_OK;
}


/**
 * @brief メインアプリケーション
 * @details
 * ADC初期化後、土壌水分センサーとCDSセンサーと温度/湿度センサーの測定を行う。
 * 測定値はログに出力され、共有データに保存される。
 * Wi-Fi接続が完了すると、HTTPサーバーが起動し、測定値をWebブラウザから確認できる。
 * BLEが有効な場合、測定値はBLE通知として送信される。
 * すべての測定処理は3秒周期で実行される。
 * @return なし
 */
void app_main(void)
{
    adc_oneshot_unit_handle_t adc_handle;

    /* ADC初期化 */
    ESP_ERROR_CHECK(adc_init(&adc_handle));
    ESP_LOGI(TAG, "ADC Initialized");

    /* DHT11初期化 */
    ESP_ERROR_CHECK(dht11_init(DHT11_GPIO));
    ESP_LOGI(TAG, "DHT11 Initialized");

    /* センサーデータ共有領域の初期化 */
    ESP_ERROR_CHECK(sensor_data_init());
    ESP_LOGI(TAG, "Sensor Data Initialized");

    /* センサーデータ履歴の初期化 */
    ESP_ERROR_CHECK(sensor_history_init());
    ESP_LOGI(TAG, "Sensor History Initialized");

    /* Wi-Fi初期化・接続開始 */
    ESP_ERROR_CHECK(wifi_manager_init());
    ESP_LOGI(TAG, "Wi-Fi initialized");

    /* BLE初期化 */
    esp_err_t ble_ret = ble_manager_init();

    if (ble_ret != ESP_OK) {
        ESP_LOGE(TAG, "BLE initialization failed: %s", esp_err_to_name(ble_ret));
    }
    else {
        ESP_LOGI(TAG, "BLE Initialized");
    }

    /* Wi-Fi接続完了を最大10秒待機 */
    esp_err_t ret = wifi_manager_wait_connected(10000);

    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Wi-Fi connection established");
    }
    else {
        ESP_LOGW(TAG, "Wi-Fi connection timeout");
    }

    /* HTTPサーバー起動 */
    ESP_ERROR_CHECK(web_server_start());
    ESP_LOGI(TAG, "Web Server initialized");

    ESP_LOGI(TAG, "Plant Monitoring System Start");

    /* メインループ */
    while (1)
    {
        sensor_data_t data = {0};

        int soil_raw = 0;
        int moisture_percentage = 0;
        int light_raw = 0;
        int light_percentage = 0;

        /* 土壌水分センサー */
        ret = soil_sensor_read(adc_handle, &soil_raw, &moisture_percentage);

        if (ret == ESP_OK) {
            data.soil_raw = soil_raw;
            data.soil_moisture = moisture_percentage;
            data.soil_valid = true;

            ESP_LOGI(TAG, "Soil ADC Raw = %d", soil_raw);
            ESP_LOGI(TAG, "Soil Moisture = %d%%", moisture_percentage);
        } else {
            ESP_LOGE(TAG, "Soil sensor read failed");
        }

        /* CdS照度センサー */
        ret = cds_sensor_read(adc_handle, &light_raw, &light_percentage);

        if (ret == ESP_OK) {
            data.cds_raw = light_raw;
            data.light = light_percentage;
            data.light_valid = true;

            ESP_LOGI(TAG, "CDS ADC Raw = %d", light_raw);
            ESP_LOGI(TAG, "Light = %d%%", light_percentage);
        } else {
            ESP_LOGE(TAG, "CDS sensor read failed");
        }

        /* DHT11温度・湿度センサー */
        dht11_data_t dht_data = {0};
        ret = dht11_read(&dht_data);
        if (ret == ESP_OK) {
            data.temperature = dht_data.temperature;
            data.humidity = dht_data.humidity;
            data.dht11_valid = true;

            ESP_LOGI(TAG, "Temperature = %.1f C", dht_data.temperature);
            ESP_LOGI(TAG, "Humidity = %.1f %%RH", dht_data.humidity);
        } else {
            ESP_LOGE(TAG, "DHT11 read failed: %s", esp_err_to_name(ret));
        }

        /* 電源ONしてからの稼働時間取得 */
        data.uptime_ms = (uint32_t)(esp_timer_get_time() / 1000);

        /* 最新測定値を共有データに保存 */
        ESP_ERROR_CHECK(sensor_data_set(&data));

        /* 測定履歴に追加 */
        ESP_ERROR_CHECK(sensor_history_add(&data));

        /* BLE通知 */
        esp_err_t ble_ret = ble_manager_notify(&data);
        if (ble_ret != ESP_OK && ble_ret != ESP_ERR_INVALID_STATE) {
            ESP_LOGW(TAG, "BLE notification error: %s", esp_err_to_name(ble_ret));
        }

        /* 3秒周期で測定 */
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
