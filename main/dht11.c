/**
 * @file    dht11.c
 * @brief   DHT11 Temperature and Humidity Sensor Driver
 *
 * @details
 * ESP32-S3のRMT RXを使用してDHT11の40bitデータを受信する。
 * GPIOのオープンドレイン出力で開始信号を生成し、
 * RMTで受信パルス幅を測定する。
 *
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-22
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "driver/gpio.h"
#include "driver/rmt_rx.h"

#include "dht11.h"

/* RMT設定 */
#define DHT11_RMT_RESOLUTION_HZ  1000000
#define DHT11_RMT_MEM_BLOCK      64
#define DHT11_RMT_BUFFER_SIZE    64

/* 通信タイミング */
#define DHT11_START_LOW_US       18000
#define DHT11_START_RELEASE_US   30
#define DHT11_RX_TIMEOUT_MS      100
#define DHT11_MIN_INTERVAL_MS    2000

/* データ設定 */
#define DHT11_DATA_BITS          40
#define DHT11_BIT_THRESHOLD_US   50

static const char *TAG = "DHT11";

static gpio_num_t s_gpio_num;
static rmt_channel_handle_t s_rx_channel = NULL;
static QueueHandle_t s_rx_queue = NULL;
static bool s_initialized = false;
static TickType_t s_last_read_tick;
static bool s_has_read = false;

/* RMT受信バッファ */
static rmt_symbol_word_t s_rx_symbols[DHT11_RMT_BUFFER_SIZE];


/**
 * @brief RMT受信完了コールバック
 *
 * @param[in] channel   RMTチャンネル
 * @param[in] edata     受信イベントデータ
 * @param[in] user_data FreeRTOSキュー
 * @return 高優先度タスクへの切り替え要求
 */
static bool dht11_rx_callback(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *edata, void *user_data)
{
    (void)channel;

    BaseType_t task_woken = pdFALSE;
    QueueHandle_t queue = (QueueHandle_t)user_data;

    xQueueSendFromISR(queue, edata, &task_woken);

    return task_woken == pdTRUE;
}



/**
 * @brief DHT11受信データのデコード
 *
 * @details
 * RMTで受信したHIGH→LOW形式のシンボルから
 * HIGHパルス幅を解析して40bitのデータを復元する。
 *
 * @param[in]  symbols RMT受信シンボル
 * @param[in]  count   受信シンボル数
 * @param[out] data    温度・湿度
 *
 * @return ESP_OKまたはエラーコード
 */
static esp_err_t dht11_decode(const rmt_symbol_word_t *symbols, size_t count, dht11_data_t *data)
{
    uint8_t bytes[5] = {0};

    if (symbols == NULL || data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /*
     * 今回の受信波形はHIGH→LOW形式。
     *
     * Symbol[0] : DHT11応答HIGH 約80us + データLOW
     * Symbol[1] : bit0 HIGH + 次ビットLOW
     * ...
     *
     * Symbol[1]～Symbol[40]をデコードする。
     */
    if (count < 41) {
        ESP_LOGW(TAG, "Insufficient symbols: %u",
                 (unsigned)count);
        return ESP_ERR_INVALID_RESPONSE;
    }

    for (int i = 0; i < 40; i++)
    {
        const rmt_symbol_word_t *s = &symbols[i + 1];

        if (s->level0 != 1 || s->level1 != 0) {
            ESP_LOGW(TAG, "Invalid signal level at bit %d", i);
            return ESP_ERR_INVALID_RESPONSE;
        }

        uint32_t high_us = s->duration0;

        if (high_us < 15 || high_us > 100) {
            ESP_LOGW(TAG, "Invalid pulse width at bit %d: %u", i, (unsigned)high_us);
            return ESP_ERR_INVALID_RESPONSE;
        }

        int bit = (high_us > DHT11_BIT_THRESHOLD_US) ? 1 : 0;

        bytes[i / 8] <<= 1;
        bytes[i / 8] |= bit;
    }

    /* チェックサム検証 */
    uint8_t checksum = (uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]);

    if (checksum != bytes[4]) {
        ESP_LOGW(TAG, "Checksum mismatch: calculated=%02X received=%02X", checksum, bytes[4]);
        return ESP_ERR_INVALID_CRC;
    }

    /* 温度・湿度変換 */
    float humidity = bytes[0] + bytes[1] / 10.0f;
    float temperature = (bytes[2] & 0x7F) + bytes[3] / 10.0f;

    if (bytes[2] & 0x80) {
        temperature = -temperature;
    }

    data->humidity = humidity;
    data->temperature = temperature;

    return ESP_OK;
}



/**
 * @brief DHT11初期化
 *
 * @param[in] gpio_num DATA端子のGPIO番号
 * @return ESP_OKまたはエラーコード
 */
esp_err_t dht11_init(gpio_num_t gpio_num)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (!GPIO_IS_VALID_GPIO(gpio_num)) {
        return ESP_ERR_INVALID_ARG;
    }

    s_gpio_num = gpio_num;

    /* GPIOを入力兼オープンドレイン出力に設定 */
    gpio_config_t gpio_config_data = {
        .pin_bit_mask = (1ULL << gpio_num),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&gpio_config_data);

    if (ret != ESP_OK) {
        return ret;
    }

    /* DATAライン解放 */
    ESP_ERROR_CHECK(gpio_set_level(gpio_num, 1));

    /* 受信完了通知用キュー */
    s_rx_queue = xQueueCreate(1, sizeof(rmt_rx_done_event_data_t));

    if (s_rx_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* RMT RXチャンネル作成 */
    rmt_rx_channel_config_t rx_config = {
        .gpio_num = gpio_num,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = DHT11_RMT_RESOLUTION_HZ,
        .mem_block_symbols = DHT11_RMT_MEM_BLOCK,
        .flags.with_dma = false,
    };

    ret = rmt_new_rx_channel(&rx_config, &s_rx_channel);

    if (ret != ESP_OK) {
        goto cleanup;
    }

    rmt_rx_event_callbacks_t callbacks = {
        .on_recv_done = dht11_rx_callback,
    };

    ret = rmt_rx_register_event_callbacks(
        s_rx_channel, &callbacks, s_rx_queue
    );

    if (ret != ESP_OK) {
        goto cleanup;
    }

    ret = rmt_enable(s_rx_channel);

    if (ret != ESP_OK) {
        goto cleanup;
    }

    s_initialized = true;
    s_has_read = false;

    ESP_LOGI(TAG, "DHT11 initialized on GPIO%d", gpio_num);

    return ESP_OK;

cleanup:
    if (s_rx_channel != NULL) {
        rmt_del_channel(s_rx_channel);
        s_rx_channel = NULL;
    }

    vQueueDelete(s_rx_queue);
    s_rx_queue = NULL;

    return ret;
}


/**
 * @brief DHT11から温度・湿度を取得
 *
 * @param[out] data 測定結果
 * @return ESP_OKまたはエラーコード
 *
 * @note 2秒以上の測定間隔を確保すること
 */
esp_err_t dht11_read(dht11_data_t *data)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 測定間隔の確認 */
    TickType_t now = xTaskGetTickCount();

    if (s_has_read && (now - s_last_read_tick) < pdMS_TO_TICKS(DHT11_MIN_INTERVAL_MS)) {
        return ESP_ERR_INVALID_STATE;
    }

    s_last_read_tick = now;
    s_has_read = true;

    /* 前回の受信通知をクリア */
    xQueueReset(s_rx_queue);

    /* 開始信号：LOWを18ms維持 */
    esp_err_t ret = gpio_set_level(s_gpio_num, 0);

    if (ret != ESP_OK) {
        return ret;
    }

    esp_rom_delay_us(DHT11_START_LOW_US);

    /*
     * DATAラインを解放してからRMT受信を開始する。
     * 受信開始後のエッジを取得する。
     */
    rmt_receive_config_t receive_config = {
        .signal_range_min_ns = 1000,
        .signal_range_max_ns = 250000,
    };

    /* DATAラインを解放 */
    gpio_set_level(s_gpio_num, 1);

    ret = rmt_receive(s_rx_channel, s_rx_symbols, sizeof(s_rx_symbols), &receive_config);

    if (ret != ESP_OK) {
        return ret;
    }

    /* RMT受信完了待ち */
    rmt_rx_done_event_data_t rx_data;

    if (xQueueReceive(s_rx_queue, &rx_data, pdMS_TO_TICKS(DHT11_RX_TIMEOUT_MS) ) != pdTRUE) {
        ESP_LOGW(TAG, "RMT receive timeout");
        rmt_disable(s_rx_channel);
        rmt_enable(s_rx_channel);
        return ESP_ERR_TIMEOUT;
    }

#if 0
    ESP_LOGI(TAG, "Received symbols: %u", (unsigned int)rx_data.num_symbols);
    for (size_t i = 0; i < rx_data.num_symbols && i < 5; i++){
        const rmt_symbol_word_t *s = &rx_data.received_symbols[i];

        ESP_LOGI(TAG,
            "[%u] L0=%d D0=%u, L1=%d D1=%u",
            (unsigned)i,
            s->level0,
            (unsigned)s->duration0,
            s->level1,
            (unsigned)s->duration1);
    }
#endif

    /* 40bitデコード */
    return dht11_decode(rx_data.received_symbols, rx_data.num_symbols, data);
}
