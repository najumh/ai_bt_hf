/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "wifi_manager.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <string.h>

static const char *TAG = "WIFI_MGR";

/* Event group bits */
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

/* Maximum retry attempts */
#define WIFI_MAX_RETRY 5

/* State */
static EventGroupHandle_t s_wifi_event_group = NULL;
static wifi_mgr_status_t s_status = WIFI_MGR_DISCONNECTED;
static wifi_mgr_event_cb_t s_event_cb = NULL;
static int s_retry_num = 0;
static bool s_initialized = false;
static esp_ip4_addr_t s_ip_addr = {0};

static void notify_status(wifi_mgr_status_t status) {
  s_status = status;
  if (s_event_cb) {
    s_event_cb(status);
  }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
    notify_status(WIFI_MGR_CONNECTING);
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    if (s_retry_num < WIFI_MAX_RETRY) {
      esp_wifi_connect();
      s_retry_num++;
      ESP_LOGI(TAG, "Retry connecting to AP... (%d/%d)", s_retry_num,
               WIFI_MAX_RETRY);
    } else {
      xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
      notify_status(WIFI_MGR_FAILED);
      ESP_LOGE(TAG, "Failed to connect to AP");
    }
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    s_ip_addr = event->ip_info.ip;
    ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
    s_retry_num = 0;
    xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    notify_status(WIFI_MGR_CONNECTED);
  }
}

esp_err_t wifi_mgr_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  s_wifi_event_group = xEventGroupCreate();
  if (s_wifi_event_group == NULL) {
    ESP_LOGE(TAG, "Failed to create event group");
    return ESP_ERR_NO_MEM;
  }

  ESP_ERROR_CHECK(esp_netif_init());

  /* Create event loop - may already exist, that's OK */
  esp_err_t err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    ESP_LOGE(TAG, "Failed to create event loop: %s", esp_err_to_name(err));
    return err;
  }

  esp_netif_create_default_wifi_sta();

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL,
      &instance_any_id));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL,
      &instance_got_ip));

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

  s_initialized = true;
  ESP_LOGI(TAG, "WiFi manager initialized");
  return ESP_OK;
}

esp_err_t wifi_mgr_connect(const char *ssid, const char *password) {
  if (!s_initialized) {
    ESP_LOGE(TAG, "WiFi manager not initialized");
    return ESP_ERR_INVALID_STATE;
  }

  if (ssid == NULL || strlen(ssid) == 0) {
    ESP_LOGE(TAG, "Invalid SSID");
    return ESP_ERR_INVALID_ARG;
  }

  /* Reset retry counter */
  s_retry_num = 0;

  /* Clear event bits */
  xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

  wifi_config_t wifi_config = {0};
  strncpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid) - 1);
  if (password) {
    strncpy((char *)wifi_config.sta.password, password,
            sizeof(wifi_config.sta.password) - 1);
  }
  wifi_config.sta.threshold.authmode =
      password && strlen(password) > 0 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
  ESP_ERROR_CHECK(esp_wifi_start());

  ESP_LOGI(TAG, "Connecting to SSID: %s", ssid);

  /* Wait for connection result */
  EventBits_t bits = xEventGroupWaitBits(
      s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT, pdFALSE, pdFALSE,
      pdMS_TO_TICKS(30000));

  if (bits & WIFI_CONNECTED_BIT) {
    ESP_LOGI(TAG, "Connected to AP SSID: %s", ssid);
    return ESP_OK;
  } else if (bits & WIFI_FAIL_BIT) {
    ESP_LOGE(TAG, "Failed to connect to SSID: %s", ssid);
    return ESP_FAIL;
  } else {
    ESP_LOGE(TAG, "Connection timeout");
    return ESP_ERR_TIMEOUT;
  }
}

esp_err_t wifi_mgr_disconnect(void) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  esp_err_t ret = esp_wifi_disconnect();
  if (ret == ESP_OK) {
    notify_status(WIFI_MGR_DISCONNECTED);
  }
  return ret;
}

bool wifi_mgr_is_connected(void) { return s_status == WIFI_MGR_CONNECTED; }

wifi_mgr_status_t wifi_mgr_get_status(void) { return s_status; }

void wifi_mgr_register_callback(wifi_mgr_event_cb_t cb) { s_event_cb = cb; }

esp_err_t wifi_mgr_get_ip(char *ip_str) {
  if (ip_str == NULL) {
    return ESP_ERR_INVALID_ARG;
  }

  if (s_status != WIFI_MGR_CONNECTED) {
    return ESP_ERR_INVALID_STATE;
  }

  sprintf(ip_str, IPSTR, IP2STR(&s_ip_addr));
  return ESP_OK;
}
