/**
 * @file    sensor_history.h
 * @brief   Sensor measurement history
 */

#ifndef SENSOR_HISTORY_H
#define SENSOR_HISTORY_H

#include <stddef.h>
#include "esp_err.h"
#include "sensor_data.h"

#define SENSOR_HISTORY_MAX 100

esp_err_t sensor_history_init(void);

esp_err_t sensor_history_add(const sensor_data_t *data);

esp_err_t sensor_history_get(
    sensor_data_t *buffer,
    size_t buffer_size,
    size_t *count
);

#endif