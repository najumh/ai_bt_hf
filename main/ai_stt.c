/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "ai_stt.h"
#include "ai_config.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "AI_STT";

/* Whisper API endpoint */
#define WHISPER_API_URL AI_OPENAI_BASE_URL "/audio/transcriptions"

/* WAV header structure */
typedef struct __attribute__((packed)) {
  char riff[4];             /* "RIFF" */
  uint32_t file_size;       /* File size - 8 */
  char wave[4];             /* "WAVE" */
  char fmt[4];              /* "fmt " */
  uint32_t fmt_size;        /* 16 for PCM */
  uint16_t audio_format;    /* 1 for PCM */
  uint16_t num_channels;    /* 1 for mono */
  uint32_t sample_rate;     /* Sample rate */
  uint32_t byte_rate;       /* Sample rate * channels * bits/8 */
  uint16_t block_align;     /* Channels * bits/8 */
  uint16_t bits_per_sample; /* 16 */
  char data[4];             /* "data" */
  uint32_t data_size;       /* Audio data size */
} wav_header_t;

static bool s_initialized = false;

/* HTTP response buffer */
static char *s_response_buffer = NULL;
static int s_response_len = 0;

static esp_err_t http_event_handler(esp_http_client_event_t *evt) {
  switch (evt->event_id) {
  case HTTP_EVENT_ON_DATA:
    /* Handle both chunked and non-chunked responses */
    if (s_response_buffer && evt->data_len > 0) {
      int available = AI_HTTP_BUFFER_SIZE - s_response_len - 1;
      if (available > 0) {
        int copy_len = (evt->data_len < available) ? evt->data_len : available;
        memcpy(s_response_buffer + s_response_len, evt->data, copy_len);
        s_response_len += copy_len;
        s_response_buffer[s_response_len] = '\0';
      }
    }
    break;
  default:
    break;
  }
  return ESP_OK;
}

static void create_wav_header(wav_header_t *header, uint32_t sample_rate,
                              uint32_t data_size) {
  memcpy(header->riff, "RIFF", 4);
  header->file_size = data_size + sizeof(wav_header_t) - 8;
  memcpy(header->wave, "WAVE", 4);
  memcpy(header->fmt, "fmt ", 4);
  header->fmt_size = 16;
  header->audio_format = 1; /* PCM */
  header->num_channels = 1; /* Mono */
  header->sample_rate = sample_rate;
  header->bits_per_sample = 16;
  header->byte_rate = sample_rate * 1 * 16 / 8;
  header->block_align = 1 * 16 / 8;
  memcpy(header->data, "data", 4);
  header->data_size = data_size;
}

esp_err_t ai_stt_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  s_response_buffer = (char *)malloc(AI_HTTP_BUFFER_SIZE);
  if (s_response_buffer == NULL) {
    ESP_LOGE(TAG, "Failed to allocate response buffer");
    return ESP_ERR_NO_MEM;
  }

  s_initialized = true;
  ESP_LOGI(TAG, "STT module initialized");
  return ESP_OK;
}

esp_err_t ai_stt_transcribe(const uint8_t *audio_data, size_t audio_len,
                            uint32_t sample_rate, char *transcript,
                            size_t transcript_len) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  if (audio_data == NULL || audio_len == 0 || transcript == NULL ||
      transcript_len == 0) {
    return ESP_ERR_INVALID_ARG;
  }

  const ai_config_t *config = ai_config_get();
  if (config->openai_api_key[0] == '\0') {
    ESP_LOGE(TAG, "OpenAI API key not configured");
    return ESP_ERR_INVALID_STATE;
  }

  ESP_LOGI(TAG, "Transcribing %u bytes of audio at %lu Hz",
           (unsigned int)audio_len, (unsigned long)sample_rate);

  /* Create WAV header */
  wav_header_t wav_header;
  create_wav_header(&wav_header, sample_rate, audio_len);

  /* Calculate total size of multipart body */
  /* We need to construct a multipart/form-data request */

  /* Boundary for multipart */
  const char *boundary = "----ESP32AudioBoundary";

  /* Build multipart body parts */
  char part_model[128];
  snprintf(part_model, sizeof(part_model),
           "--%s\r\n"
           "Content-Disposition: form-data; name=\"model\"\r\n\r\n"
           "%s\r\n",
           boundary, AI_STT_MODEL);

  char part_file_header[256];
  snprintf(part_file_header, sizeof(part_file_header),
           "--%s\r\n"
           "Content-Disposition: form-data; name=\"file\"; "
           "filename=\"audio.wav\"\r\n"
           "Content-Type: audio/wav\r\n\r\n",
           boundary);

  char part_end[64];
  snprintf(part_end, sizeof(part_end), "\r\n--%s--\r\n", boundary);

  /* Calculate total body size */
  size_t wav_total_size = sizeof(wav_header) + audio_len;
  size_t body_size = strlen(part_model) + strlen(part_file_header) +
                     wav_total_size + strlen(part_end);

  /* Allocate body buffer */
  uint8_t *body = (uint8_t *)malloc(body_size);
  if (body == NULL) {
    ESP_LOGE(TAG, "Failed to allocate body buffer");
    return ESP_ERR_NO_MEM;
  }

  /* Build the body */
  size_t offset = 0;
  memcpy(body + offset, part_model, strlen(part_model));
  offset += strlen(part_model);

  memcpy(body + offset, part_file_header, strlen(part_file_header));
  offset += strlen(part_file_header);

  memcpy(body + offset, &wav_header, sizeof(wav_header));
  offset += sizeof(wav_header);

  memcpy(body + offset, audio_data, audio_len);
  offset += audio_len;

  memcpy(body + offset, part_end, strlen(part_end));
  offset += strlen(part_end);

  /* Prepare authorization header */
  char auth_header[280];
  snprintf(auth_header, sizeof(auth_header), "Bearer %s",
           config->openai_api_key);

  char content_type[80];
  snprintf(content_type, sizeof(content_type),
           "multipart/form-data; boundary=%s", boundary);

  /* Reset response buffer */
  s_response_len = 0;
  memset(s_response_buffer, 0, AI_HTTP_BUFFER_SIZE);

  /* Configure HTTP client - use host/path instead of URL */
  esp_http_client_config_t http_config = {
      .host = "api.openai.com",
      .port = 443,
      .path = "/v1/audio/transcriptions",
      .method = HTTP_METHOD_POST,
      .event_handler = http_event_handler,
      .timeout_ms = AI_HTTP_TIMEOUT_MS,
      .buffer_size = 2048,
      .transport_type = HTTP_TRANSPORT_OVER_SSL,
      .crt_bundle_attach = esp_crt_bundle_attach,
  };

  esp_http_client_handle_t client = esp_http_client_init(&http_config);
  if (client == NULL) {
    ESP_LOGE(TAG, "Failed to init HTTP client");
    free(body);
    return ESP_FAIL;
  }

  esp_http_client_set_header(client, "Authorization", auth_header);
  esp_http_client_set_header(client, "Content-Type", content_type);
  esp_http_client_set_post_field(client, (char *)body, body_size);

  esp_err_t err = esp_http_client_perform(client);

  if (err == ESP_OK) {
    int status = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "HTTP response code: %d", status);

    if (status == 200) {
      /* Parse JSON response */
      cJSON *root = cJSON_Parse(s_response_buffer);
      if (root != NULL) {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        if (text && cJSON_IsString(text)) {
          strncpy(transcript, text->valuestring, transcript_len - 1);
          transcript[transcript_len - 1] = '\0';
          ESP_LOGI(TAG, "Transcription: %s", transcript);
        } else {
          ESP_LOGE(TAG, "No text in response");
          err = ESP_FAIL;
        }
        cJSON_Delete(root);
      } else {
        ESP_LOGE(TAG, "Failed to parse JSON response: %s", s_response_buffer);
        err = ESP_FAIL;
      }
    } else {
      ESP_LOGE(TAG, "HTTP error: %d, response: %s", status, s_response_buffer);
      err = ESP_FAIL;
    }
  } else {
    ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
  }

  esp_http_client_cleanup(client);
  free(body);

  return err;
}
