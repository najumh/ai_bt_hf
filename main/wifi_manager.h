/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief WiFi connection status
 */
typedef enum {
  WIFI_MGR_DISCONNECTED = 0,
  WIFI_MGR_CONNECTING,
  WIFI_MGR_CONNECTED,
  WIFI_MGR_FAILED
} wifi_mgr_status_t;

/**
 * @brief WiFi event callback type
 */
typedef void (*wifi_mgr_event_cb_t)(wifi_mgr_status_t status);

/**
 * @brief Initialize WiFi manager
 * @return ESP_OK on success
 */
esp_err_t wifi_mgr_init(void);

/**
 * @brief Start WiFi connection
 * @param ssid WiFi SSID
 * @param password WiFi password
 * @return ESP_OK on success
 */
esp_err_t wifi_mgr_connect(const char *ssid, const char *password);

/**
 * @brief Disconnect from WiFi
 * @return ESP_OK on success
 */
esp_err_t wifi_mgr_disconnect(void);

/**
 * @brief Check if WiFi is connected
 * @return true if connected
 */
bool wifi_mgr_is_connected(void);

/**
 * @brief Get current WiFi status
 * @return Current status
 */
wifi_mgr_status_t wifi_mgr_get_status(void);

/**
 * @brief Register event callback
 * @param cb Callback function
 */
void wifi_mgr_register_callback(wifi_mgr_event_cb_t cb);

/**
 * @brief Get IP address as string
 * @param ip_str Buffer to store IP string (at least 16 bytes)
 * @return ESP_OK on success
 */
esp_err_t wifi_mgr_get_ip(char *ip_str);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_MANAGER_H */
