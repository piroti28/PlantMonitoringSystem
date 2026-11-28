
/**
 * @file    web_server.h
 * @brief   Plant Monitor HTTP Server
 */

#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "esp_err.h"

/**
 * @brief HTTPサーバーを起動する
 */
esp_err_t web_server_start(void);

#endif
