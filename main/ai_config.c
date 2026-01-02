/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "ai_config.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <string.h>

static const char *TAG = "AI_CONFIG";
static const char *NVS_NAMESPACE = "ai_config";

/* Keys for NVS storage */
static const char *NVS_KEY_WIFI_SSID = "wifi_ssid";
static const char *NVS_KEY_WIFI_PASS = "wifi_pass";
static const char *NVS_KEY_API_KEY = "api_key";
static const char *NVS_KEY_AUTO_ANS = "auto_answer";

/* Current configuration */
static ai_config_t s_config = {0};
static bool s_initialized = false;

esp_err_t ai_config_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  /* Load configuration from NVS */
  esp_err_t ret = ai_config_load(&s_config);
  if (ret != ESP_OK && ret != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGE(TAG, "Failed to load config from NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  /* Set defaults if not configured */
  /* TODO: Replace with your WiFi credentials for testing */
  if (s_config.wifi_ssid[0] == '\0') {
    /* Default credentials - configure via .env file or NVS */
    /* Copy .env.example to .env and fill in your credentials */
    strncpy(s_config.wifi_ssid, "YOUR_WIFI_SSID", AI_WIFI_SSID_MAX_LEN);
    strncpy(s_config.wifi_password, "YOUR_WIFI_PASSWORD", AI_WIFI_PASS_MAX_LEN);
    ESP_LOGW(TAG, "Using placeholder WiFi credentials - please configure!");
  }

  /* Configure your OpenAI API key via .env file or NVS */
  if (s_config.openai_api_key[0] == '\0') {
    /* Copy .env.example to .env and add your API key */
    strncpy(
        s_config.openai_api_key,
        "YOUR_OPENAI_API_KEY",
        AI_OPENAI_API_KEY_MAX_LEN);
    ESP_LOGW(TAG, "Using placeholder API key - please configure!");
  }

  s_config.auto_answer = true; /* Default to auto-answer */
  s_initialized = true;

  ESP_LOGI(TAG, "AI Config initialized");
  return ESP_OK;
}

esp_err_t ai_config_load(ai_config_t *config) {
  if (config == NULL) {
    return ESP_ERR_INVALID_ARG;
  }

  nvs_handle_t handle;
  esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
  if (ret != ESP_OK) {
    return ret;
  }

  size_t len;

  /* Load WiFi SSID */
  len = AI_WIFI_SSID_MAX_LEN + 1;
  ret = nvs_get_str(handle, NVS_KEY_WIFI_SSID, config->wifi_ssid, &len);
  if (ret != ESP_OK && ret != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGW(TAG, "Failed to load WiFi SSID: %s", esp_err_to_name(ret));
  }

  /* Load WiFi password */
  len = AI_WIFI_PASS_MAX_LEN + 1;
  ret = nvs_get_str(handle, NVS_KEY_WIFI_PASS, config->wifi_password, &len);
  if (ret != ESP_OK && ret != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGW(TAG, "Failed to load WiFi password: %s", esp_err_to_name(ret));
  }

  /* Load API key */
  len = AI_OPENAI_API_KEY_MAX_LEN + 1;
  ret = nvs_get_str(handle, NVS_KEY_API_KEY, config->openai_api_key, &len);
  if (ret != ESP_OK && ret != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGW(TAG, "Failed to load API key: %s", esp_err_to_name(ret));
  }

  /* Load auto-answer setting */
  uint8_t auto_ans = 1;
  ret = nvs_get_u8(handle, NVS_KEY_AUTO_ANS, &auto_ans);
  config->auto_answer = (auto_ans != 0);

  nvs_close(handle);
  return ESP_OK;
}

esp_err_t ai_config_save(const ai_config_t *config) {
  if (config == NULL) {
    return ESP_ERR_INVALID_ARG;
  }

  nvs_handle_t handle;
  esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to open NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  /* Save WiFi SSID */
  ret = nvs_set_str(handle, NVS_KEY_WIFI_SSID, config->wifi_ssid);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to save WiFi SSID: %s", esp_err_to_name(ret));
  }

  /* Save WiFi password */
  ret = nvs_set_str(handle, NVS_KEY_WIFI_PASS, config->wifi_password);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to save WiFi password: %s", esp_err_to_name(ret));
  }

  /* Save API key */
  ret = nvs_set_str(handle, NVS_KEY_API_KEY, config->openai_api_key);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to save API key: %s", esp_err_to_name(ret));
  }

  /* Save auto-answer setting */
  ret = nvs_set_u8(handle, NVS_KEY_AUTO_ANS, config->auto_answer ? 1 : 0);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to save auto-answer: %s", esp_err_to_name(ret));
  }

  ret = nvs_commit(handle);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to commit NVS: %s", esp_err_to_name(ret));
  }

  nvs_close(handle);
  return ret;
}

esp_err_t ai_config_set_wifi(const char *ssid, const char *password) {
  if (ssid == NULL || password == NULL) {
    return ESP_ERR_INVALID_ARG;
  }

  if (strlen(ssid) > AI_WIFI_SSID_MAX_LEN ||
      strlen(password) > AI_WIFI_PASS_MAX_LEN) {
    return ESP_ERR_INVALID_SIZE;
  }

  strncpy(s_config.wifi_ssid, ssid, AI_WIFI_SSID_MAX_LEN);
  s_config.wifi_ssid[AI_WIFI_SSID_MAX_LEN] = '\0';

  strncpy(s_config.wifi_password, password, AI_WIFI_PASS_MAX_LEN);
  s_config.wifi_password[AI_WIFI_PASS_MAX_LEN] = '\0';

  esp_err_t ret = ai_config_save(&s_config);
  if (ret == ESP_OK) {
    ESP_LOGI(TAG, "WiFi credentials saved for SSID: %s", ssid);
  }

  return ret;
}

esp_err_t ai_config_set_api_key(const char *api_key) {
  if (api_key == NULL) {
    return ESP_ERR_INVALID_ARG;
  }

  if (strlen(api_key) > AI_OPENAI_API_KEY_MAX_LEN) {
    return ESP_ERR_INVALID_SIZE;
  }

  strncpy(s_config.openai_api_key, api_key, AI_OPENAI_API_KEY_MAX_LEN);
  s_config.openai_api_key[AI_OPENAI_API_KEY_MAX_LEN] = '\0';

  esp_err_t ret = ai_config_save(&s_config);
  if (ret == ESP_OK) {
    ESP_LOGI(TAG, "OpenAI API key saved");
  }

  return ret;
}

const ai_config_t *ai_config_get(void) { return &s_config; }
