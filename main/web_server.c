
/**
 * @file    web_server.c
 * @brief   Plant Monitor HTTP Server
 * @author  Piroft
 * @version 0.1.0
 * @date    2026-11-22
 */

#include <stdio.h>
#include <stdlib.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "cJSON.h"

#include "sensor_data.h"
#include "web_server.h"
#include "sensor_history.h"


static const char *TAG = "WEB_SERVER";
static httpd_handle_t s_server = NULL;

/* HTML */
static const char s_html[] =
"<!DOCTYPE html>"
"<html lang=\"ja\">"
"<head>"
"<meta charset=\"UTF-8\">"
"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"

"<title>植木鉢チェッカー</title>"

"<style>"
"body{font-family:Arial,sans-serif;background:#f3f7f4;"
"margin:0;padding:24px;color:#24352a;}"
"h1{text-align:center;color:#237547;}"
".grid{display:grid;grid-template-columns:repeat(2,1fr);"
"gap:16px;max-width:650px;margin:25px auto;}"
".card{background:white;padding:25px 10px;text-align:center;"
"border-radius:15px;box-shadow:0 3px 12px #0001;}"
".label{font-size:17px;color:#666;}"
".value{font-size:32px;font-weight:bold;margin-top:12px;}"
"#status{text-align:center;color:#666;}"
"@media(max-width:480px){.grid{grid-template-columns:1fr;}}"
".history{max-width:650px;margin:30px auto;}"
".history h2{text-align:center;color:#333;}"
"#history-status{text-align:center;color:#666;}"
".chart-card{background:#fff;color:#333;"
"border:1px solid #ddd;border-radius:15px;"
"padding:16px;margin:16px 0;}"
".chart-card h3{margin:0 0 12px;font-size:16px;}"
".chart-card canvas{display:block;width:100%;height:auto;}"
"</style>"

"</head>"
"<body>"
"<h1>🌱 植木鉢チェッカー</h1>"
"<p id=\"status\">接続中...</p>"
"<div class=\"grid\">"
"<div class=\"card\"><div class=\"label\">💧 土壌水分</div>"
"<div class=\"value\" id=\"soil\">--</div></div>"
"<div class=\"card\"><div class=\"label\">☀️ 照度</div>"
"<div class=\"value\" id=\"light\">--</div></div>"
"<div class=\"card\"><div class=\"label\">🌡️ 温度</div>"
"<div class=\"value\" id=\"temperature\">--</div></div>"
"<div class=\"card\"><div class=\"label\">💦 湿度</div>"
"<div class=\"value\" id=\"humidity\">--</div></div>"
"</div>"

"<section class=\"history\">"
"<h2>測定履歴</h2>"
"<p id=\"history-status\">履歴を取得中...</p>"

"<div class=\"chart-card\">"
"<h3>💧 土壌水分 (%)</h3>"
"<canvas id=\"soil-chart\" width=\"640\" height=\"240\"></canvas>"
"</div>"

"<div class=\"chart-card\">"
"<h3>☀️ 照度 (%)</h3>"
"<canvas id=\"light-chart\" width=\"640\" height=\"240\"></canvas>"
"</div>"

"<div class=\"chart-card\">"
"<h3>🌡️ 温度 (℃)</h3>"
"<canvas id=\"temperature-chart\" width=\"640\" height=\"240\"></canvas>"
"</div>"

"<div class=\"chart-card\">"
"<h3>💦 湿度 (%RH)</h3>"
"<canvas id=\"humidity-chart\" width=\"640\" height=\"240\"></canvas>"
"</div>"
"</section>"

"<script>"
"async function update(){"
"try{"
"const r=await fetch('/api/sensors',{cache:'no-store'});"
"if(!r.ok)throw new Error('HTTP '+r.status);"
"const d=await r.json();"
"document.getElementById('soil').textContent="
"d.soil_moisture===null?'--':d.soil_moisture+' %';"
"document.getElementById('light').textContent="
"d.light===null?'--':d.light+' %';"
"document.getElementById('temperature').textContent="
"d.temperature===null?'--':d.temperature.toFixed(1)+' ℃';"
"document.getElementById('humidity').textContent="
"d.humidity===null?'--':d.humidity.toFixed(1)+' %RH';"
"document.getElementById('status').textContent='通信中・自動更新 2秒';"
"}catch(e){"
"document.getElementById('status').textContent='通信エラー: '+e.message;"
"}"
"}"
"update();"
"setInterval(update,2000);"
"function drawChart(id,samples,key,color,min,max){"
"const canvas=document.getElementById(id);"
"const ctx=canvas.getContext('2d');"
"const w=canvas.width,h=canvas.height;"
"const L=52,R=16,T=16,B=32;"
"const pw=w-L-R,ph=h-T-B;"
"ctx.clearRect(0,0,w,h);"
"ctx.font='12px Arial';"
"ctx.lineWidth=1;"
"const valid=samples.filter(s=>"
"Number.isFinite(s.uptime_ms)&&Number.isFinite(s[key]));"
"if(valid.length===0){"
"ctx.fillStyle='#94a3b8';"
"ctx.fillText('No data',L,T+20);"
"return;"
"}"
"if(min===null||max===null){"
"const values=valid.map(s=>s[key]);"
"const lo=Math.min(...values),hi=Math.max(...values);"
"const pad=Math.max((hi-lo)*0.1,0.5);"
"min=lo-pad;max=hi+pad;"
"}"
"for(let i=0;i<=4;i++){"
"const y=T+ph*i/4;"
"const v=max-(max-min)*i/4;"
"ctx.strokeStyle='#334155';"
"ctx.beginPath();ctx.moveTo(L,y);ctx.lineTo(w-R,y);ctx.stroke();"
"ctx.fillStyle='#94a3b8';ctx.textAlign='right';"
"ctx.fillText(v.toFixed(1),L-8,y+4);"
"}"
"const first=samples[0].uptime_ms;"
"const last=samples[samples.length-1].uptime_ms;"
"const span=Math.max(last-first,1);"
"const xOf=t=>L+pw*(t-first)/span;"
"const yOf=v=>T+ph*(max-v)/(max-min);"
"ctx.strokeStyle=color;ctx.fillStyle=color;ctx.lineWidth=2;"
"ctx.beginPath();"
"let connected=false;"
"for(const s of samples){"
"if(!Number.isFinite(s.uptime_ms)||!Number.isFinite(s[key])){"
"connected=false;continue;"
"}"
"const x=xOf(s.uptime_ms),y=yOf(s[key]);"
"if(connected)ctx.lineTo(x,y);else ctx.moveTo(x,y);"
"connected=true;"
"}"
"ctx.stroke();"
"for(const s of valid){"
"ctx.beginPath();"
"ctx.arc(xOf(s.uptime_ms),yOf(s[key]),2,0,Math.PI*2);"
"ctx.fill();"
"}"
"ctx.fillStyle='#94a3b8';"
"ctx.textAlign='left';"
"ctx.fillText(((last-first)/1000).toFixed(0)+'s ago',L,h-8);"
"ctx.textAlign='right';ctx.fillText('Latest',w-R,h-8);"
"}"
"async function updateHistory(){"
"const status=document.getElementById('history-status');"
"try{"
"const r=await fetch('/api/history',{cache:'no-store'});"
"if(!r.ok)throw new Error('HTTP '+r.status);"
"const d=await r.json();"
"if(!Array.isArray(d.samples))throw new Error('Invalid history');"
"drawChart('soil-chart',d.samples,'soil_moisture','#38bdf8',0,100);"
"drawChart('light-chart',d.samples,'light','#fbbf24',0,100);"
"drawChart('temperature-chart',d.samples,'temperature','#fb7185',null,null);"
"drawChart('humidity-chart',d.samples,'humidity','#a78bfa',0,100);"
"status.textContent='履歴 '+d.samples.length+' 件';"
"}catch(e){"
"status.textContent='履歴取得エラー: '+e.message;"
"}finally{"
"setTimeout(updateHistory,6000);"
"}"
"}"
"updateHistory();"
"</script>"
"</body>"
"</html>";

/**
 * @brief GET / : HTMLを返す
 */
static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");

    return httpd_resp_send(req, s_html, HTTPD_RESP_USE_STRLEN);
}

/**
 * @brief GET /api/sensors : JSONを返す
 */
static esp_err_t sensors_get_handler(httpd_req_t *req)
{
    sensor_data_t data;

    esp_err_t ret = sensor_data_get(&data);

    if (ret != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Sensor data unavailable");
        return ESP_FAIL;
    }

    cJSON *json = cJSON_CreateObject();

    if (json == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }

    if (data.soil_valid) {
        cJSON_AddNumberToObject(json, "soil_moisture", data.soil_moisture);
        cJSON_AddNumberToObject(json, "soil_raw", data.soil_raw);
    } else {
        cJSON_AddNullToObject(json, "soil_moisture");
        cJSON_AddNullToObject(json, "soil_raw");
    }

    if (data.light_valid) {
        cJSON_AddNumberToObject(json, "light", data.light);
        cJSON_AddNumberToObject(json, "cds_raw", data.cds_raw);
    } else {
        cJSON_AddNullToObject(json, "light");
        cJSON_AddNullToObject(json, "cds_raw");
    }

    if (data.dht11_valid) {
        cJSON_AddNumberToObject(json, "temperature", data.temperature);
        cJSON_AddNumberToObject(json, "humidity", data.humidity);
    } else {
        cJSON_AddNullToObject(json, "temperature");
        cJSON_AddNullToObject(json, "humidity");
    }

    cJSON_AddNumberToObject(json, "uptime_ms", data.uptime_ms);

    char *response = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);

    if (response == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON encoding failed");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    ret = httpd_resp_sendstr(req, response);

    cJSON_free(response);

    return ret;
}

/**
 * @brief 有効な測定値は数値、無効な測定値はnullとして追加
 */
static bool json_add_measurement(cJSON *object, const char *name, bool valid, double value)
{
    if (valid) {
        return cJSON_AddNumberToObject(object, name, value) != NULL;
    }

    return cJSON_AddNullToObject(object, name) != NULL;
}

/**
 * @brief GET /api/history : 測定履歴をJSONで返す
 */
static esp_err_t history_get_handler(httpd_req_t *req)
{
    esp_err_t ret = ESP_FAIL;
    sensor_data_t *history = NULL;
    cJSON *root = NULL;
    char *response = NULL;
    size_t count = 0;

    /*
     * HTTPサーバータスクのスタックを圧迫しないよう、
     * 100件分のコピー先はヒープに確保する。
     */
    history = malloc(SENSOR_HISTORY_MAX * sizeof(*history));

    if (history == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "History buffer allocation failed");
        goto cleanup;
    }

    ret = sensor_history_get(history, SENSOR_HISTORY_MAX, &count);

    if (ret != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "History unavailable");
        ret = ESP_FAIL;
        goto cleanup;
    }

    root = cJSON_CreateObject();

    if (root == NULL) {
        goto json_error;
    }

    if (cJSON_AddNumberToObject(root, "count", (double)count) == NULL) {
        goto json_error;
    }

    cJSON *samples = cJSON_AddArrayToObject(root, "samples");

    if (samples == NULL) {
        goto json_error;
    }

    for (size_t i = 0; i < count; i++) {
        const sensor_data_t *d = &history[i];

        cJSON *sample = cJSON_CreateObject();

        if (sample == NULL) {
            goto json_error;
        }

        if (!cJSON_AddItemToArray(samples, sample)) {
            cJSON_Delete(sample);
            goto json_error;
        }

        if (cJSON_AddNumberToObject(
                sample, "uptime_ms", (double)d->uptime_ms) == NULL ||
            !json_add_measurement(
                sample, "soil_moisture",
                d->soil_valid, d->soil_moisture) ||
            !json_add_measurement(
                sample, "light",
                d->light_valid, d->light) ||
            !json_add_measurement(
                sample, "temperature",
                d->dht11_valid, d->temperature) ||
            !json_add_measurement(
                sample, "humidity",
                d->dht11_valid, d->humidity)) {
            goto json_error;
        }
    }

    /* JSON生成後は履歴のコピーを保持する必要がない */
    free(history);
    history = NULL;

    response = cJSON_PrintUnformatted(root);

    if (response == NULL) {
        goto json_error;
    }

    cJSON_Delete(root);
    root = NULL;

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    ret = httpd_resp_sendstr(req, response);
    goto cleanup;

json_error:
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON encoding failed");
    ret = ESP_FAIL;

cleanup:
    free(history);
    cJSON_Delete(root);

    if (response != NULL) {
        cJSON_free(response);
    }

    return ret;
}

/**
 * @brief HTTPサーバー起動
 */
esp_err_t web_server_start(void)
{
    if (s_server != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    config.server_port = 80;
    config.lru_purge_enable = true;

    esp_err_t ret = httpd_start(&s_server, &config);

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server start failed");
        return ret;
    }

    httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t sensors_uri = {
        .uri = "/api/sensors",
        .method = HTTP_GET,
        .handler = sensors_get_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t history_uri = {
        .uri = "/api/history",
        .method = HTTP_GET,
        .handler = history_get_handler,
        .user_ctx = NULL,
    };

    ret = httpd_register_uri_handler(s_server, &root_uri);

    if (ret == ESP_OK) {
        ret = httpd_register_uri_handler(s_server, &sensors_uri);
    }

    if (ret == ESP_OK) {
        ret = httpd_register_uri_handler(s_server, &history_uri);
    }

    if (ret != ESP_OK) {
        httpd_stop(s_server);
        s_server = NULL;
        return ret;
    }

    ESP_LOGI(TAG, "HTTP server started on port 80");

    return ESP_OK;
}
