/**
 * @file    ble_manager.h
 * @brief   BLE manager
 */

#pragma once

#include "esp_err.h"
#include "sensor_data.h"

esp_err_t ble_manager_init(void);
esp_err_t ble_manager_notify(const sensor_data_t *data);