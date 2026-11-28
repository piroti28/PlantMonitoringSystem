/**
 * @file    sensor_history.c
 * @brief   Ring buffer for sensor history
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-27
 */

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "sensor_history.h"

static sensor_data_t s_history[SENSOR_HISTORY_MAX];

static size_t s_head = 0;
static size_t s_count = 0;

static SemaphoreHandle_t s_mutex = NULL;

/**
 * @brief 履歴バッファ初期化
 */
esp_err_t sensor_history_init(void)
{
    if (s_mutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_mutex = xSemaphoreCreateMutex();

    if (s_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    memset(s_history, 0, sizeof(s_history));

    s_head = 0;
    s_count = 0;

    return ESP_OK;
}

/**
 * @brief 測定履歴を1件追加
 */
esp_err_t sensor_history_add(const sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100))
        != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    s_history[s_head] = *data;

    s_head = (s_head + 1) % SENSOR_HISTORY_MAX;

    if (s_count < SENSOR_HISTORY_MAX) {
        s_count++;
    }

    xSemaphoreGive(s_mutex);

    return ESP_OK;
}

/**
 * @brief 古い順に測定履歴を取得
 */
esp_err_t sensor_history_get(
    sensor_data_t *buffer,
    size_t buffer_size,
    size_t *count)
{
    if (buffer == NULL || count == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100))
        != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    if (buffer_size < s_count) {
        xSemaphoreGive(s_mutex);
        return ESP_ERR_INVALID_SIZE;
    }

    size_t start = (s_head + SENSOR_HISTORY_MAX - s_count) % SENSOR_HISTORY_MAX;

    for (size_t i = 0; i < s_count; i++) {
        size_t index = (start + i) % SENSOR_HISTORY_MAX;
        buffer[i] = s_history[index];
    }

    *count = s_count;

    xSemaphoreGive(s_mutex);

    return ESP_OK;
}