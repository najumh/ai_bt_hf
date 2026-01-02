/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "ai_tts.h"
#include "ai_config.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "AI_TTS";

/* TTS API endpoint */
#define TTS_API_URL AI_OPENAI_BASE_URL "/audio/speech"

static bool s_initialized = false;

/* Audio response buffer */
static uint8_t *s_audio_buffer = NULL;
static size_t s_audio_len = 0;
static size_t s_audio_buffer_size = 0;
static volatile bool s_receiving_audio = false;  /* Flag to control reception */

static esp_err_t http_event_handler(esp_http_client_event_t *evt) {
  switch (evt->event_id) {
  case HTTP_EVENT_ON_DATA:
    /* Only process if we're actively receiving and have a valid buffer */
    if (s_receiving_audio && s_audio_buffer != NULL && evt->data_len > 0) {
      size_t available = s_audio_buffer_size - s_audio_len;
      if (evt->data_len <= available) {
        memcpy(s_audio_buffer + s_audio_len, evt->data, evt->data_len);
        s_audio_len += evt->data_len;
      } else if (available > 0) {
        /* Partial copy what fits */
        memcpy(s_audio_buffer + s_audio_len, evt->data, available);
        s_audio_len += available;
        ESP_LOGW(TAG, "Audio buffer full, truncating");
      }
      /* Silently ignore if buffer is completely full */
    }
    break;
  case HTTP_EVENT_DISCONNECTED:
    s_receiving_audio = false;
    break;
  default:
    break;
  }
  return ESP_OK;
}

esp_err_t ai_tts_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  s_initialized = true;
  ESP_LOGI(TAG, "TTS module initialized");
  return ESP_OK;
}

void ai_tts_deinit(void) { s_initialized = false; }

esp_err_t ai_tts_synthesize(const char *text, uint8_t *audio_data,
                            size_t *audio_len, uint32_t sample_rate) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  if (text == NULL || audio_data == NULL || audio_len == NULL ||
      *audio_len == 0) {
    return ESP_ERR_INVALID_ARG;
  }

  const ai_config_t *config = ai_config_get();
  if (config->openai_api_key[0] == '\0') {
    ESP_LOGE(TAG, "OpenAI API key not configured");
    return ESP_ERR_INVALID_STATE;
  }

  ESP_LOGI(TAG, "Synthesizing: %s", text);

  /* Build JSON request */
  cJSON *root = cJSON_CreateObject();
  cJSON_AddStringToObject(root, "model", AI_TTS_MODEL);
  cJSON_AddStringToObject(root, "input", text);
  cJSON_AddStringToObject(root, "voice", AI_TTS_VOICE);

  /* OpenAI TTS outputs mp3/opus/aac/flac/wav/pcm
   * For ESP32 HFP, we need PCM at the right sample rate
   * We'll request PCM and handle resampling if needed */
  cJSON_AddStringToObject(root, "response_format", "pcm");

  /* Note: OpenAI TTS outputs at 24kHz. We need to resample for HFP (8kHz/16kHz)
   * For simplicity, we'll use the raw output and let HFP handle it
   * In production, you'd want to resample properly */

  char *json_body = cJSON_Print(root);
  cJSON_Delete(root);

  if (json_body == NULL) {
    ESP_LOGE(TAG, "Failed to create JSON body");
    return ESP_ERR_NO_MEM;
  }

  ESP_LOGD(TAG, "Request body: %s", json_body);

  /* Prepare authorization header */
  char auth_header[280];
  snprintf(auth_header, sizeof(auth_header), "Bearer %s",
           config->openai_api_key);

  /* Set up audio buffer for receiving */
  s_audio_buffer = audio_data;
  s_audio_buffer_size = *audio_len;
  s_audio_len = 0;
  s_receiving_audio = true;  /* Enable audio reception */

  /* Configure HTTP client - use host/path instead of URL */
  esp_http_client_config_t http_config = {
      .host = "api.openai.com",
      .port = 443,
      .path = "/v1/audio/speech",
      .method = HTTP_METHOD_POST,
      .event_handler = http_event_handler,
      .timeout_ms = AI_HTTP_TIMEOUT_MS,
      .buffer_size = 4096,
      .buffer_size_tx = 1024,
      .transport_type = HTTP_TRANSPORT_OVER_SSL,
      .crt_bundle_attach = esp_crt_bundle_attach,
  };

  esp_http_client_handle_t client = esp_http_client_init(&http_config);
  if (client == NULL) {
    ESP_LOGE(TAG, "Failed to init HTTP client");
    free(json_body);
    return ESP_FAIL;
  }

  esp_http_client_set_header(client, "Authorization", auth_header);
  esp_http_client_set_header(client, "Content-Type", "application/json");
  esp_http_client_set_post_field(client, json_body, strlen(json_body));

  esp_err_t err = esp_http_client_perform(client);

  /* Stop receiving audio immediately after request completes */
  s_receiving_audio = false;
  
  free(json_body);

  if (err == ESP_OK) {
    int status = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "HTTP response code: %d, audio size: %u bytes", status,
             (unsigned int)s_audio_len);

    if (status == 200) {
      *audio_len = s_audio_len;

      /* Note: OpenAI TTS outputs 24kHz mono 16-bit PCM
       * HFP uses 8kHz (CVSD) or 16kHz (mSBC)
       * Simple downsampling by skipping samples:
       * 24kHz -> 8kHz: take every 3rd sample
       * 24kHz -> 16kHz: take every 1.5 sample (or use linear interpolation)
       * For better quality, use a proper resampler library */

      if (sample_rate == 8000) {
        /* Downsample 24kHz to 8kHz (take every 3rd sample) */
        size_t input_samples = s_audio_len / 2; /* 16-bit samples */
        size_t output_samples = input_samples / 3;
        int16_t *in = (int16_t *)audio_data;
        int16_t *out = (int16_t *)audio_data;

        for (size_t i = 0; i < output_samples; i++) {
          out[i] = in[i * 3];
        }

        *audio_len = output_samples * 2;
        ESP_LOGI(TAG, "Resampled 24kHz -> 8kHz: %u bytes",
                 (unsigned int)*audio_len);
      } else if (sample_rate == 16000) {
        /* Downsample 24kHz to 16kHz (take every 1.5 samples, approximate with
         * 2/3) */
        size_t input_samples = s_audio_len / 2;
        size_t output_samples = (input_samples * 2) / 3;
        int16_t *in = (int16_t *)audio_data;
        int16_t *out = (int16_t *)audio_data;

        for (size_t i = 0; i < output_samples; i++) {
          size_t src_idx = (i * 3) / 2;
          out[i] = in[src_idx];
        }

        *audio_len = output_samples * 2;
        ESP_LOGI(TAG, "Resampled 24kHz -> 16kHz: %u bytes",
                 (unsigned int)*audio_len);
      }

      ESP_LOGI(TAG, "TTS synthesis complete: %u bytes at %lu Hz",
               (unsigned int)*audio_len, (unsigned long)sample_rate);
    } else {
      /* On error, response might be JSON */
      ESP_LOGE(TAG, "TTS API error: %d", status);
      err = ESP_FAIL;
    }
  } else {
    ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
  }

  esp_http_client_cleanup(client);
  s_audio_buffer = NULL;
  s_audio_buffer_size = 0;

  return err;
}
