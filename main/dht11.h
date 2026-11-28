/**
 * @file    dht11.h
 * @brief   DHT11 Temperature and Humidity Sensor Driver
 * @author  Piroft
 */

#ifndef DHT11_H
#define DHT11_H

#include "esp_err.h"
#include "driver/gpio.h"

/**
 * @brief DHT11の測定データ
 */
typedef struct
{
    float temperature;
    float humidity;
} dht11_data_t;

/**
 * @brief DHT11初期化
 *
 * @param[in] gpio_num DATA端子のGPIO番号
 * @return ESP_OKまたはエラーコード
 */
esp_err_t dht11_init(gpio_num_t gpio_num);

/**
 * @brief DHT11温度・湿度取得
 *
 * @param[out] data 測定結果
 * @return ESP_OKまたはエラーコード
 */
esp_err_t dht11_read(dht11_data_t *data);

#endif
