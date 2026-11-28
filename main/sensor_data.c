/**
 * @file    sensor_data.c
 * @brief   Shared Sensor Data Implementation
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-22
 */

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "sensor_data.h"

static sensor_data_t s_sensor_data;
static SemaphoreHandle_t s_mutex = NULL;

esp_err_t sensor_data_init(void)
{
    if (s_mutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(&s_sensor_data, 0, sizeof(s_sensor_data));

    s_mutex = xSemaphoreCreateMutex();

    if (s_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

esp_err_t sensor_data_set(const sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    s_sensor_data = *data;

    xSemaphoreGive(s_mutex);

    return ESP_OK;
}

esp_err_t sensor_data_get(sensor_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    *data = s_sensor_data;

    xSemaphoreGive(s_mutex);

    return ESP_OK;
}
