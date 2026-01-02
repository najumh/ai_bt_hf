/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "audio_processor.h"
#include "ai_config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

static const char *TAG = "AUDIO_PROC";

/* Audio buffer sizes */
#define RECORD_BUFFER_SIZE AI_AUDIO_BUFFER_SIZE
#define PLAYBACK_BUFFER_SIZE AI_AUDIO_BUFFER_SIZE

/* Simple VAD threshold (energy-based) */
#define VAD_SILENCE_THRESHOLD 100

/* State */
static audio_state_t s_state = AUDIO_STATE_IDLE;
static audio_format_t s_format = {.sample_rate = AI_AUDIO_SAMPLE_RATE_CVSD,
                                  .bits_per_sample = AI_AUDIO_BITS_PER_SAMPLE,
                                  .channels = AI_AUDIO_CHANNELS,
                                  .is_msbc = false};

/* Recording buffer */
static uint8_t *s_record_buffer = NULL;
static size_t s_record_pos = 0;
static audio_buffer_ready_cb_t s_record_cb = NULL;
static SemaphoreHandle_t s_record_mutex = NULL;

/* Playback buffer */
static uint8_t *s_playback_buffer = NULL;
static size_t s_playback_pos = 0;
static size_t s_playback_len = 0;
static SemaphoreHandle_t s_playback_mutex = NULL;

/* VAD state */
static uint32_t s_silence_start_ms = 0;
static bool s_speech_detected = false;

static bool s_initialized = false;

esp_err_t audio_processor_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  /* Allocate recording buffer */
  s_record_buffer = (uint8_t *)malloc(RECORD_BUFFER_SIZE);
  if (s_record_buffer == NULL) {
    ESP_LOGE(TAG, "Failed to allocate record buffer");
    return ESP_ERR_NO_MEM;
  }

  /* Allocate playback buffer */
  s_playback_buffer = (uint8_t *)malloc(PLAYBACK_BUFFER_SIZE);
  if (s_playback_buffer == NULL) {
    ESP_LOGE(TAG, "Failed to allocate playback buffer");
    free(s_record_buffer);
    s_record_buffer = NULL;
    return ESP_ERR_NO_MEM;
  }

  /* Create mutexes */
  s_record_mutex = xSemaphoreCreateMutex();
  s_playback_mutex = xSemaphoreCreateMutex();

  if (s_record_mutex == NULL || s_playback_mutex == NULL) {
    ESP_LOGE(TAG, "Failed to create mutexes");
    audio_processor_deinit();
    return ESP_ERR_NO_MEM;
  }

  s_initialized = true;
  ESP_LOGI(TAG, "Audio processor initialized (record: %dKB, playback: %dKB)",
           RECORD_BUFFER_SIZE / 1024, PLAYBACK_BUFFER_SIZE / 1024);

  return ESP_OK;
}

void audio_processor_deinit(void) {
  if (s_record_buffer) {
    free(s_record_buffer);
    s_record_buffer = NULL;
  }
  if (s_playback_buffer) {
    free(s_playback_buffer);
    s_playback_buffer = NULL;
  }
  if (s_record_mutex) {
    vSemaphoreDelete(s_record_mutex);
    s_record_mutex = NULL;
  }
  if (s_playback_mutex) {
    vSemaphoreDelete(s_playback_mutex);
    s_playback_mutex = NULL;
  }

  s_initialized = false;
}

esp_err_t audio_processor_start_recording(audio_buffer_ready_cb_t cb) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  xSemaphoreTake(s_record_mutex, portMAX_DELAY);

  s_record_pos = 0;
  s_record_cb = cb;
  s_state = AUDIO_STATE_RECORDING;
  s_silence_start_ms = 0;
  s_speech_detected = false;

  xSemaphoreGive(s_record_mutex);

  ESP_LOGI(TAG, "Recording started");
  return ESP_OK;
}

/* Get pointer to recorded audio buffer and its length */
esp_err_t audio_processor_get_recorded_audio(const uint8_t **data, size_t *len) {
  if (!s_initialized || data == NULL || len == NULL) {
    return ESP_ERR_INVALID_ARG;
  }
  
  xSemaphoreTake(s_record_mutex, portMAX_DELAY);
  *data = s_record_buffer;
  *len = s_record_pos;
  xSemaphoreGive(s_record_mutex);
  
  return ESP_OK;
}

void audio_processor_stop_recording(void) {
  if (!s_initialized) {
    return;
  }

  xSemaphoreTake(s_record_mutex, portMAX_DELAY);

  /* Notify callback with collected audio */
  if (s_record_cb && s_record_pos > 0) {
    ESP_LOGI(TAG, "Recording stopped, %u bytes captured",
             (unsigned int)s_record_pos);
    s_record_cb(s_record_buffer, s_record_pos);
  }

  s_record_cb = NULL;
  s_state = AUDIO_STATE_IDLE;

  xSemaphoreGive(s_record_mutex);
}

void audio_processor_feed_audio(const uint8_t *data, size_t len) {
  /* This function is called from Bluetooth callback context - NO mutex! */
  if (!s_initialized || s_state != AUDIO_STATE_RECORDING || data == NULL ||
      len == 0 || s_record_buffer == NULL) {
    return;
  }

  /* Calculate remaining space using volatile read */
  size_t pos = s_record_pos;
  size_t remaining = RECORD_BUFFER_SIZE - pos;
  size_t to_copy = (len < remaining) ? len : remaining;

  if (to_copy > 0) {
    memcpy(s_record_buffer + pos, data, to_copy);
    s_record_pos = pos + to_copy;
  }

  /* Note: buffer full detection will be handled in the pipeline task, 
   * not here in the ISR context */
}

esp_err_t audio_processor_play_audio(const uint8_t *data, size_t len) {
  if (!s_initialized || data == NULL || len == 0) {
    return ESP_ERR_INVALID_ARG;
  }

  if (len > PLAYBACK_BUFFER_SIZE) {
    ESP_LOGE(TAG, "Audio data too large: %u > %u", (unsigned int)len,
             PLAYBACK_BUFFER_SIZE);
    return ESP_ERR_NO_MEM;
  }

  xSemaphoreTake(s_playback_mutex, portMAX_DELAY);

  memcpy(s_playback_buffer, data, len);
  s_playback_len = len;
  s_playback_pos = 0;
  s_state = AUDIO_STATE_PLAYING;

  xSemaphoreGive(s_playback_mutex);

  ESP_LOGI(TAG, "Playback started, %u bytes", (unsigned int)len);
  return ESP_OK;
}

size_t audio_processor_get_playback_data(uint8_t *data, size_t len) {
  /* This function is called from Bluetooth ISR context - NO mutex allowed! */
  if (!s_initialized || data == NULL || len == 0) {
    return 0;
  }
  
  /* Use volatile reads to get current state */
  size_t pos = s_playback_pos;
  size_t total_len = s_playback_len;
  
  if (pos >= total_len || s_playback_buffer == NULL) {
    return 0;
  }

  size_t remaining = total_len - pos;
  size_t to_copy = (len < remaining) ? len : remaining;

  if (to_copy > 0) {
    memcpy(data, s_playback_buffer + pos, to_copy);
    s_playback_pos = pos + to_copy;
  }

  /* Check if playback finished */
  if (s_playback_pos >= total_len) {
    s_state = AUDIO_STATE_IDLE;
    s_playback_len = 0;
    s_playback_pos = 0;
  }

  return to_copy;
}

bool audio_processor_has_playback_data(void) {
  if (!s_initialized) {
    return false;
  }
  return s_playback_pos < s_playback_len;
}

void audio_processor_set_format(uint32_t sample_rate, bool is_msbc) {
  s_format.sample_rate = sample_rate;
  s_format.is_msbc = is_msbc;
  ESP_LOGI(TAG, "Audio format set: %lu Hz, %s", (unsigned long)sample_rate,
           is_msbc ? "mSBC" : "CVSD");
}

const audio_format_t *audio_processor_get_format(void) { return &s_format; }

audio_state_t audio_processor_get_state(void) { return s_state; }

void audio_processor_reset(void) {
  if (!s_initialized) {
    return;
  }

  xSemaphoreTake(s_record_mutex, portMAX_DELAY);

  /* Only reset recording state - preserve playback so audio continues sending */
  s_record_pos = 0;
  s_record_cb = NULL;
  s_silence_start_ms = 0;
  s_speech_detected = false;
  
  /* Only set state to IDLE if not currently playing */
  if (s_state != AUDIO_STATE_PLAYING) {
    s_state = AUDIO_STATE_IDLE;
  }

  xSemaphoreGive(s_record_mutex);

  ESP_LOGI(TAG, "Audio processor reset (playback preserved)");
}

bool audio_processor_detect_silence(uint32_t silence_ms) {
  if (!s_initialized || s_state != AUDIO_STATE_RECORDING) {
    return false;
  }

  /* Simple energy-based VAD on recent samples */
  xSemaphoreTake(s_record_mutex, portMAX_DELAY);

  bool is_silent = false;

  /* Look at last 100 samples to calculate energy */
  if (s_record_pos >= 200) { /* 100 samples * 2 bytes */
    int16_t *samples = (int16_t *)(s_record_buffer + s_record_pos - 200);
    int32_t energy = 0;

    for (int i = 0; i < 100; i++) {
      int16_t sample = samples[i];
      energy += (sample > 0) ? sample : -sample;
    }
    energy /= 100;

    if (energy < VAD_SILENCE_THRESHOLD) {
      if (!s_speech_detected) {
        /* Haven't detected speech yet, don't count silence */
      } else if (s_silence_start_ms == 0) {
        s_silence_start_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
      } else {
        uint32_t now_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if ((now_ms - s_silence_start_ms) >= silence_ms) {
          is_silent = true;
        }
      }
    } else {
      s_speech_detected = true;
      s_silence_start_ms = 0;
    }
  }

  xSemaphoreGive(s_record_mutex);

  return is_silent;
}
