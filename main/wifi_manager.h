/**
 * @file    wifi_manager.h
 * @brief   Wi-Fi Station Manager
 * @author  Piroft
 */

#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdint.h>
#include "esp_err.h"

/**
 * @brief Wi-Fi Stationの初期化と接続開始
 *
 * @return ESP_OKまたはエラーコード
 */
esp_err_t wifi_manager_init(void);

/**
 * @brief Wi-Fi接続完了を待機する
 *
 * @param[in] timeout_ms タイムアウト時間（ms）
 * @return ESP_OKまたはエラーコード
 */
esp_err_t wifi_manager_wait_connected(uint32_t timeout_ms);

#endif
