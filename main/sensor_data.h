
/**
 * @file    sensor_data.h
 * @brief   Shared Sensor Data
 */

#ifndef SENSOR_DATA_H
#define SENSOR_DATA_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct
{
    int soil_raw;
    int soil_moisture;
    int cds_raw;
    int light;
    float temperature;
    float humidity;

    bool soil_valid;
    bool light_valid;
    bool dht11_valid;

    uint32_t uptime_ms;
} sensor_data_t;

/**
 * @brief センサー共有データ初期化
 */
esp_err_t sensor_data_init(void);

/**
 * @brief 共有データを更新
 */
esp_err_t sensor_data_set(const sensor_data_t *data);

/**
 * @brief 共有データを取得
 */
esp_err_t sensor_data_get(sensor_data_t *data);

#endif
