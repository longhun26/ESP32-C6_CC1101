#include "http_srv.h"
#include "web_ui.h"
#include "cc1101.h"
#include "wifi_mgr.h"
#include "board_io.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "cJSON.h"

static const char *TAG = "http_srv";

static esp_err_t read_req_body(httpd_req_t *req, char *buf, size_t max_len)
{
    if (req->content_len <= 0 || (size_t)req->content_len >= max_len) {
        return ESP_ERR_INVALID_SIZE;
    }
    int received = 0;
    while (received < req->content_len) {
        int r = httpd_req_recv(req, buf + received, req->content_len - received);
        if (r <= 0) {
            return ESP_FAIL;
        }
        received += r;
    }
    buf[received] = '\0';
    return ESP_OK;
}

static esp_err_t send_json(httpd_req_t *req, cJSON *root)
{
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, str);
    free(str);
    return err;
}

static esp_err_t handle_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, WEB_UI_HTML);
}

static esp_err_t handle_status(httpd_req_t *req)
{
    cc1101_status_t st;
    cc1101_get_status(&st);

    wifi_mgr_info_t wi;
    wifi_mgr_get_info(&wi);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "detected", st.detected);
    cJSON_AddNumberToObject(root, "partnum", st.partnum);
    cJSON_AddNumberToObject(root, "version", st.version);
    cJSON_AddNumberToObject(root, "marcstate", st.marcstate);
    cJSON_AddNumberToObject(root, "rssi_dbm", st.rssi_dbm);
    cJSON_AddBoolToObject(root, "rx_active", st.rx_active);
    cJSON_AddNumberToObject(root, "rx_count", st.rx_count);
    cJSON_AddNumberToObject(root, "tx_count", st.tx_count);
    cJSON_AddNumberToObject(root, "rx_crc_err_count", st.rx_crc_err_count);

    cJSON *wobj = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wobj, "ap_ssid", wi.ap_ssid);
    cJSON_AddStringToObject(wobj, "ap_ip", wi.ap_ip);
    cJSON_AddBoolToObject(wobj, "sta_configured", wi.sta_configured);
    cJSON_AddBoolToObject(wobj, "sta_connected", wi.sta_connected);
    cJSON_AddStringToObject(wobj, "sta_ssid", wi.sta_ssid);
    cJSON_AddStringToObject(wobj, "sta_ip", wi.sta_ip);

    return send_json(req, root);
}

static esp_err_t handle_get_config(httpd_req_t *req)
{
    cc1101_config_t cfg;
    cc1101_get_config(&cfg);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "freq_mhz", cfg.freq_mhz);
    cJSON_AddNumberToObject(root, "modulation", cfg.modulation);
    cJSON_AddNumberToObject(root, "datarate_kbps", cfg.datarate_kbps);
    cJSON_AddNumberToObject(root, "deviation_khz", cfg.deviation_khz);
    cJSON_AddNumberToObject(root, "rx_bw_khz", cfg.rx_bw_khz);
    cJSON_AddNumberToObject(root, "channel", cfg.channel);
    cJSON_AddNumberToObject(root, "ch_spacing_khz", cfg.ch_spacing_khz);
    cJSON_AddNumberToObject(root, "sync_mode", cfg.sync_mode);
    cJSON_AddNumberToObject(root, "sync_word", cfg.sync_word);
    cJSON_AddBoolToObject(root, "variable_len", cfg.variable_len);
    cJSON_AddNumberToObject(root, "pkt_len", cfg.pkt_len);
    cJSON_AddBoolToObject(root, "crc_en", cfg.crc_en);
    cJSON_AddBoolToObject(root, "drop_crc_err", cfg.drop_crc_err);
    cJSON_AddBoolToObject(root, "white_data", cfg.white_data);
    cJSON_AddNumberToObject(root, "addr_chk", cfg.addr_chk);
    cJSON_AddNumberToObject(root, "dev_addr", cfg.dev_addr);
    cJSON_AddNumberToObject(root, "tx_power_dbm", cfg.tx_power_dbm);
    cJSON_AddBoolToObject(root, "continuous_rx", cfg.continuous_rx);
    return send_json(req, root);
}

static esp_err_t handle_post_config(httpd_req_t *req)
{
    char buf[1024];
    if (read_req_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body");
        return ESP_FAIL;
    }

    cJSON *j = cJSON_Parse(buf);
    if (!j) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    cc1101_config_t cfg;
    cc1101_get_config(&cfg);

    cJSON *it;
    if ((it = cJSON_GetObjectItem(j, "freq_mhz")) && cJSON_IsNumber(it)) cfg.freq_mhz = (float)it->valuedouble;
    if ((it = cJSON_GetObjectItem(j, "modulation")) && cJSON_IsNumber(it)) cfg.modulation = (cc1101_mod_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "datarate_kbps")) && cJSON_IsNumber(it)) cfg.datarate_kbps = (float)it->valuedouble;
    if ((it = cJSON_GetObjectItem(j, "deviation_khz")) && cJSON_IsNumber(it)) cfg.deviation_khz = (float)it->valuedouble;
    if ((it = cJSON_GetObjectItem(j, "rx_bw_khz")) && cJSON_IsNumber(it)) cfg.rx_bw_khz = (float)it->valuedouble;
    if ((it = cJSON_GetObjectItem(j, "channel")) && cJSON_IsNumber(it)) cfg.channel = (uint8_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "ch_spacing_khz")) && cJSON_IsNumber(it)) cfg.ch_spacing_khz = (float)it->valuedouble;
    if ((it = cJSON_GetObjectItem(j, "sync_mode")) && cJSON_IsNumber(it)) cfg.sync_mode = (cc1101_sync_mode_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "sync_word")) && cJSON_IsNumber(it)) cfg.sync_word = (uint16_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "variable_len")) && cJSON_IsBool(it)) cfg.variable_len = cJSON_IsTrue(it);
    if ((it = cJSON_GetObjectItem(j, "pkt_len")) && cJSON_IsNumber(it)) cfg.pkt_len = (uint8_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "crc_en")) && cJSON_IsBool(it)) cfg.crc_en = cJSON_IsTrue(it);
    if ((it = cJSON_GetObjectItem(j, "drop_crc_err")) && cJSON_IsBool(it)) cfg.drop_crc_err = cJSON_IsTrue(it);
    if ((it = cJSON_GetObjectItem(j, "white_data")) && cJSON_IsBool(it)) cfg.white_data = cJSON_IsTrue(it);
    if ((it = cJSON_GetObjectItem(j, "addr_chk")) && cJSON_IsNumber(it)) cfg.addr_chk = (uint8_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "dev_addr")) && cJSON_IsNumber(it)) cfg.dev_addr = (uint8_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "tx_power_dbm")) && cJSON_IsNumber(it)) cfg.tx_power_dbm = (int8_t)it->valueint;
    if ((it = cJSON_GetObjectItem(j, "continuous_rx")) && cJSON_IsBool(it)) cfg.continuous_rx = cJSON_IsTrue(it);

    bool save_nvs = false;
    if ((it = cJSON_GetObjectItem(j, "save_nvs")) && cJSON_IsBool(it)) save_nvs = cJSON_IsTrue(it);
    cJSON_Delete(j);

    esp_err_t err = cc1101_apply_config(&cfg);
    if (err == ESP_OK && save_nvs) {
        cc1101_save_config_nvs(&cfg);
    }
    board_led_notify(cfg.continuous_rx ? LED_STATE_RX_ACTIVE : LED_STATE_IDLE);

    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", err == ESP_OK);
    if (err != ESP_OK) {
        cJSON_AddStringToObject(res, "error", esp_err_to_name(err));
    }
    return send_json(req, res);
}

static size_t parse_hex_bytes(const char *str, uint8_t *out, size_t max_len)
{
    size_t count = 0;
    const char *p = str;
    while (*p && count < max_len) {
        while (*p && !isxdigit((unsigned char)*p)) p++;
        if (!*p) break;
        char hex[3] = { p[0], 0, 0 };
        p++;
        if (isxdigit((unsigned char)*p)) {
            hex[1] = *p;
            p++;
        }
        out[count++] = (uint8_t)strtoul(hex, NULL, 16);
    }
    return count;
}

static esp_err_t handle_tx(httpd_req_t *req)
{
    char buf[1024];
    if (read_req_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body");
        return ESP_FAIL;
    }
    cJSON *j = cJSON_Parse(buf);
    if (!j) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const char *fmt = "text";
    const char *payload = "";
    int repeat = 1;
    int interval_ms = 200;

    cJSON *it;
    if ((it = cJSON_GetObjectItem(j, "format")) && cJSON_IsString(it)) fmt = it->valuestring;
    if ((it = cJSON_GetObjectItem(j, "payload")) && cJSON_IsString(it)) payload = it->valuestring;
    if ((it = cJSON_GetObjectItem(j, "repeat")) && cJSON_IsNumber(it)) repeat = it->valueint;
    if ((it = cJSON_GetObjectItem(j, "interval_ms")) && cJSON_IsNumber(it)) interval_ms = it->valueint;

    if (repeat < 1) repeat = 1;
    if (repeat > 20) repeat = 20;
    if (interval_ms < 20) interval_ms = 20;
    if (interval_ms > 5000) interval_ms = 5000;

    uint8_t tx_data[61] = { 0 };
    size_t tx_len = 0;

    if (strcmp(fmt, "hex") == 0) {
        tx_len = parse_hex_bytes(payload, tx_data, sizeof(tx_data));
    } else {
        tx_len = strlen(payload);
        if (tx_len > sizeof(tx_data)) tx_len = sizeof(tx_data);
        memcpy(tx_data, payload, tx_len);
    }

    cJSON_Delete(j);

    esp_err_t err = ESP_OK;
    int sent = 0;
    if (tx_len == 0) {
        err = ESP_ERR_INVALID_ARG;
    } else {
        for (int i = 0; i < repeat; i++) {
            board_led_notify(LED_STATE_TX_FLASH);
            err = cc1101_transmit(tx_data, tx_len);
            if (err != ESP_OK) break;
            sent++;
            if (i + 1 < repeat) {
                vTaskDelay(pdMS_TO_TICKS(interval_ms));
            }
        }
    }

    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", err == ESP_OK);
    cJSON_AddNumberToObject(res, "sent", sent);
    cJSON_AddNumberToObject(res, "bytes", (double)tx_len);
    if (err != ESP_OK) {
        cJSON_AddStringToObject(res, "error", esp_err_to_name(err));
    }
    return send_json(req, res);
}

static esp_err_t handle_rx_get(httpd_req_t *req)
{
    uint32_t since = 0;
    char qbuf[64] = { 0 };
    if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) == ESP_OK) {
        char val[24] = { 0 };
        if (httpd_query_key_value(qbuf, "since", val, sizeof(val)) == ESP_OK) {
            since = (uint32_t)strtoul(val, NULL, 10);
        }
    }

    cc1101_rx_packet_t pkts[32];
    size_t n = cc1101_get_rx_history(pkts, 32, since);

    cJSON *root = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(root, "packets");

    char hex_str[64 * 3 + 1];
    char asc_str[65];

    for (size_t i = 0; i < n; i++) {
        const cc1101_rx_packet_t *p = &pkts[i];
        cJSON *item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "seq", p->seq);
        cJSON_AddNumberToObject(item, "ts", (double)p->timestamp_ms);
        cJSON_AddNumberToObject(item, "len", p->len);
        cJSON_AddNumberToObject(item, "rssi_dbm", p->rssi_dbm);
        cJSON_AddNumberToObject(item, "lqi", p->lqi);
        cJSON_AddBoolToObject(item, "crc_ok", p->crc_ok);

        size_t hpos = 0;
        for (uint8_t b = 0; b < p->len && b < 64; b++) {
            hpos += snprintf(hex_str + hpos, sizeof(hex_str) - hpos, "%02X ", p->data[b]);
            asc_str[b] = (p->data[b] >= 32 && p->data[b] < 127) ? (char)p->data[b] : '.';
        }
        if (hpos > 0) hex_str[hpos - 1] = '\0';
        else hex_str[0] = '\0';
        asc_str[p->len < 64 ? p->len : 64] = '\0';

        cJSON_AddStringToObject(item, "hex", hex_str);
        cJSON_AddStringToObject(item, "ascii", asc_str);
        cJSON_AddItemToArray(arr, item);
    }

    return send_json(req, root);
}

static esp_err_t handle_rx_clear(httpd_req_t *req)
{
    cc1101_clear_rx_history();
    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", true);
    return send_json(req, res);
}

static esp_err_t handle_rx_mode(httpd_req_t *req)
{
    char buf[128];
    if (read_req_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body");
        return ESP_FAIL;
    }
    cJSON *j = cJSON_Parse(buf);
    if (!j) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    cJSON *en = cJSON_GetObjectItem(j, "enable");
    bool enable = en ? cJSON_IsTrue(en) : true;
    cJSON_Delete(j);

    cc1101_set_rx_enabled(enable);
    board_led_notify(enable ? LED_STATE_RX_ACTIVE : LED_STATE_IDLE);

    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", true);
    return send_json(req, res);
}

static esp_err_t handle_wifi(httpd_req_t *req)
{
    char buf[256];
    if (read_req_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid body");
        return ESP_FAIL;
    }
    cJSON *j = cJSON_Parse(buf);
    if (!j) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    cJSON *s = cJSON_GetObjectItem(j, "ssid");
    cJSON *p = cJSON_GetObjectItem(j, "password");
    const char *ssid = (s && cJSON_IsString(s)) ? s->valuestring : "";
    const char *pass = (p && cJSON_IsString(p)) ? p->valuestring : "";
    esp_err_t err = wifi_mgr_set_sta(ssid, pass);
    cJSON_Delete(j);

    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", err == ESP_OK);
    return send_json(req, res);
}

esp_err_t http_srv_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 12;
    config.stack_size = 6144;

    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }

    const httpd_uri_t uris[] = {
        { .uri = "/",             .method = HTTP_GET,  .handler = handle_index },
        { .uri = "/api/status",   .method = HTTP_GET,  .handler = handle_status },
        { .uri = "/api/config",   .method = HTTP_GET,  .handler = handle_get_config },
        { .uri = "/api/config",   .method = HTTP_POST, .handler = handle_post_config },
        { .uri = "/api/tx",       .method = HTTP_POST, .handler = handle_tx },
        { .uri = "/api/rx",       .method = HTTP_GET,  .handler = handle_rx_get },
        { .uri = "/api/rx/clear", .method = HTTP_POST, .handler = handle_rx_clear },
        { .uri = "/api/rx/mode",  .method = HTTP_POST, .handler = handle_rx_mode },
        { .uri = "/api/wifi",     .method = HTTP_POST, .handler = handle_wifi },
    };

    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(server, &uris[i]);
    }

    ESP_LOGI(TAG, "HTTP server started on port %d", config.server_port);
    return ESP_OK;
}
