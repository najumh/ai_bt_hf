/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AI_CONFIG_H
#define AI_CONFIG_H

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* WiFi Configuration */
#define AI_WIFI_SSID_MAX_LEN 32
#define AI_WIFI_PASS_MAX_LEN 64

/* OpenAI API Configuration */
#define AI_OPENAI_API_KEY_MAX_LEN 256
#define AI_OPENAI_BASE_URL "https://api.openai.com/v1"

/* OpenAI Models */
#define AI_STT_MODEL "whisper-1"
#define AI_LLM_MODEL "gpt-4o-mini"
#define AI_TTS_MODEL "tts-1"
#define AI_TTS_VOICE "alloy"

/* Audio Configuration */
#define AI_AUDIO_SAMPLE_RATE_CVSD 8000
#define AI_AUDIO_SAMPLE_RATE_MSBC 16000
#define AI_AUDIO_BITS_PER_SAMPLE 16
#define AI_AUDIO_CHANNELS 1

/* Buffer Sizes - minimal for ESP32-WROOM (no PSRAM) */
#define AI_AUDIO_BUFFER_SIZE (8 * 1024)  /* 8KB for TTS audio */
#define AI_HTTP_BUFFER_SIZE (2 * 1024)   /* 2KB HTTP buffer */
#define AI_TEXT_BUFFER_SIZE (1024)       /* 1KB text buffer */

/* Timeouts */
#define AI_HTTP_TIMEOUT_MS 30000
#define AI_VAD_SILENCE_MS 1500 /* Silence threshold to detect end of speech */

/* System Prompt for LLM - request very short responses */
#define AI_SYSTEM_PROMPT                                                       \
  "You are a phone assistant. Give VERY brief responses (1-2 sentences max). "\
  "Be helpful but extremely concise. No greetings needed."

/* Configuration structure */
typedef struct {
  char wifi_ssid[AI_WIFI_SSID_MAX_LEN + 1];
  char wifi_password[AI_WIFI_PASS_MAX_LEN + 1];
  char openai_api_key[AI_OPENAI_API_KEY_MAX_LEN + 1];
  bool auto_answer;
} ai_config_t;

/**
 * @brief Initialize the AI configuration module
 * @return ESP_OK on success
 */
esp_err_t ai_config_init(void);

/**
 * @brief Load configuration from NVS
 * @param config Pointer to configuration structure to populate
 * @return ESP_OK on success
 */
esp_err_t ai_config_load(ai_config_t *config);

/**
 * @brief Save configuration to NVS
 * @param config Pointer to configuration structure to save
 * @return ESP_OK on success
 */
esp_err_t ai_config_save(const ai_config_t *config);

/**
 * @brief Set WiFi credentials
 * @param ssid WiFi SSID
 * @param password WiFi password
 * @return ESP_OK on success
 */
esp_err_t ai_config_set_wifi(const char *ssid, const char *password);

/**
 * @brief Set OpenAI API key
 * @param api_key OpenAI API key
 * @return ESP_OK on success
 */
esp_err_t ai_config_set_api_key(const char *api_key);

/**
 * @brief Get current configuration
 * @return Pointer to current configuration (read-only)
 */
const ai_config_t *ai_config_get(void);

#ifdef __cplusplus
}
#endif

#endif /* AI_CONFIG_H */
