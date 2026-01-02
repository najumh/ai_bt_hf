/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "ai_pipeline.h"
#include "ai_config.h"
#include "ai_llm.h"
#include "ai_stt.h"
#include "ai_tts.h"
#include "audio_processor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "wifi_manager.h"
#include <string.h>

static const char *TAG = "AI_PIPELINE";

/* Pipeline task config */
#define PIPELINE_TASK_STACK_SIZE 8192
#define PIPELINE_TASK_PRIORITY 5

/* State */
static ai_pipeline_state_t s_state = AI_PIPELINE_IDLE;
static ai_pipeline_event_cb_t s_event_cb = NULL;
static TaskHandle_t s_pipeline_task = NULL;
static SemaphoreHandle_t s_state_mutex = NULL;
static bool s_running = false;
static bool s_initialized = false;

/* Audio format */
static uint32_t s_sample_rate = AI_AUDIO_SAMPLE_RATE_CVSD;
static bool s_is_msbc = false;

/* Text buffers */
static char *s_transcript_buffer = NULL;
static char *s_response_buffer = NULL;

/* TTS audio buffer */
static uint8_t *s_tts_audio = NULL;
static size_t s_tts_audio_len = 0;

static void notify_state(ai_pipeline_state_t state, const char *info) {
  xSemaphoreTake(s_state_mutex, portMAX_DELAY);
  s_state = state;
  xSemaphoreGive(s_state_mutex);

  if (s_event_cb) {
    s_event_cb(state, info);
  }

  ESP_LOGI(TAG, "State: %d, Info: %s", state, info ? info : "(none)");
}

static void audio_ready_callback(const uint8_t *data, size_t len) {
  ESP_LOGI(TAG, "Audio buffer ready: %u bytes", (unsigned int)len);
  /* The audio data is already in the processor's buffer, we'll use it in the
   * task */
}

static void pipeline_task(void *arg) {
  ESP_LOGI(TAG, "Pipeline task started");

  while (s_running) {
    ai_pipeline_state_t current_state;

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    current_state = s_state;
    xSemaphoreGive(s_state_mutex);

    switch (current_state) {
    case AI_PIPELINE_IDLE:
      /* Waiting for call to start */
      vTaskDelay(pdMS_TO_TICKS(100));
      break;

    case AI_PIPELINE_LISTENING: {
      /* Check if buffer is full - need to get the recorded audio size */
      const uint8_t *audio_data = NULL;
      size_t audio_len = 0;
      audio_processor_get_recorded_audio(&audio_data, &audio_len);
      
      if (audio_len >= AI_AUDIO_BUFFER_SIZE - 100) {
        /* Buffer nearly full, stop and process */
        ESP_LOGI(TAG, "Record buffer full (%d bytes), processing", (int)audio_len);
        audio_processor_stop_recording();
        notify_state(AI_PIPELINE_PROCESSING, "Processing speech...");
      } else if (audio_processor_detect_silence(AI_VAD_SILENCE_MS)) {
        /* Silence detected, stop recording and process */
        ESP_LOGI(TAG, "Silence detected, stopping recording");
        audio_processor_stop_recording();
        notify_state(AI_PIPELINE_PROCESSING, "Processing speech...");
      }
      vTaskDelay(pdMS_TO_TICKS(50));
      break;
    }

    case AI_PIPELINE_PROCESSING: {
      /* Check WiFi connection */
      if (!wifi_mgr_is_connected()) {
        ESP_LOGE(TAG, "WiFi not connected");
        notify_state(AI_PIPELINE_ERROR, "No WiFi connection");
        break;
      }

      /* Get the recorded audio from processor */
      /* Note: audio_processor_stop_recording already passed data to callback
       * We need a different approach - store the data when callback is called
       */

      /* For now, we'll work with the audio in the processor's internal buffer
       */
      /* This is a simplified approach - in production you'd want a proper
       * handoff */

      /* Step 1: STT */
      ESP_LOGI(TAG, "Step 1: Speech-to-Text");
      memset(s_transcript_buffer, 0, AI_TEXT_BUFFER_SIZE);

      /* Get the recorded audio buffer */
      const uint8_t *audio_data = NULL;
      size_t audio_len = 0;
      const audio_format_t *fmt = audio_processor_get_format();
      
      esp_err_t err = audio_processor_get_recorded_audio(&audio_data, &audio_len);
      if (err != ESP_OK || audio_data == NULL || audio_len < 1000) {
        ESP_LOGW(TAG, "Not enough audio data for STT (%d bytes)", (int)audio_len);
        strcpy(s_transcript_buffer, "Hello");
        err = ESP_OK;
      } else {
        ESP_LOGI(TAG, "Transcribing %d bytes of audio at %lu Hz", 
                 (int)audio_len, (unsigned long)fmt->sample_rate);
        
        err = ai_stt_transcribe(audio_data, audio_len, fmt->sample_rate,
                                s_transcript_buffer, AI_TEXT_BUFFER_SIZE);
        if (err != ESP_OK) {
          ESP_LOGW(TAG, "STT failed, using fallback");
          strcpy(s_transcript_buffer, "Hello");
        }
      }

      if (strlen(s_transcript_buffer) == 0) {
        strcpy(s_transcript_buffer, "Hello");
      }

      ESP_LOGI(TAG, "Transcript: %s", s_transcript_buffer);

      /* Step 2: LLM */
      ESP_LOGI(TAG, "Step 2: LLM processing");
      memset(s_response_buffer, 0, AI_TEXT_BUFFER_SIZE);

      err = ai_llm_chat(s_transcript_buffer, s_response_buffer,
                        AI_TEXT_BUFFER_SIZE);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "LLM failed: %s", esp_err_to_name(err));
        strcpy(s_response_buffer,
               "I'm sorry, I couldn't process that. Please try again.");
      }

      ESP_LOGI(TAG, "LLM Response: %s", s_response_buffer);

      /* Step 3: TTS */
      ESP_LOGI(TAG, "Step 3: Text-to-Speech");
      s_tts_audio_len = AI_AUDIO_BUFFER_SIZE;

      err = ai_tts_synthesize(s_response_buffer, s_tts_audio, &s_tts_audio_len,
                              s_sample_rate);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "TTS failed: %s", esp_err_to_name(err));
        notify_state(AI_PIPELINE_ERROR, "TTS failed");
        break;
      }

      ESP_LOGI(TAG, "TTS audio ready: %u bytes", (unsigned int)s_tts_audio_len);

      /* Start playback */
      err = audio_processor_play_audio(s_tts_audio, s_tts_audio_len);
      if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start playback");
        notify_state(AI_PIPELINE_ERROR, "Playback failed");
        break;
      }

      notify_state(AI_PIPELINE_SPEAKING, "Playing response...");
      break;
    }

    case AI_PIPELINE_SPEAKING:
      /* Wait for playback to finish */
      if (!audio_processor_has_playback_data()) {
        ESP_LOGI(TAG, "Playback finished, ready to listen again");

        /* Start listening again (multi-turn) */
        audio_processor_start_recording(audio_ready_callback);
        notify_state(AI_PIPELINE_LISTENING, "Listening...");
      }
      vTaskDelay(pdMS_TO_TICKS(50));
      break;

    case AI_PIPELINE_ERROR:
      /* Wait a bit then try to recover */
      vTaskDelay(pdMS_TO_TICKS(1000));

      /* Reset and try again */
      audio_processor_reset();
      ai_llm_reset_conversation();

      /* Start listening again */
      audio_processor_start_recording(audio_ready_callback);
      notify_state(AI_PIPELINE_LISTENING, "Listening (recovered)...");
      break;

    default:
      vTaskDelay(pdMS_TO_TICKS(100));
      break;
    }
  }

  ESP_LOGI(TAG, "Pipeline task ended");
  vTaskDelete(NULL);
}

esp_err_t ai_pipeline_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  /* Create mutex */
  s_state_mutex = xSemaphoreCreateMutex();
  if (s_state_mutex == NULL) {
    ESP_LOGE(TAG, "Failed to create mutex");
    return ESP_ERR_NO_MEM;
  }

  /* Allocate text buffers */
  s_transcript_buffer = (char *)malloc(AI_TEXT_BUFFER_SIZE);
  s_response_buffer = (char *)malloc(AI_TEXT_BUFFER_SIZE);
  s_tts_audio = (uint8_t *)malloc(AI_AUDIO_BUFFER_SIZE);

  if (s_transcript_buffer == NULL || s_response_buffer == NULL ||
      s_tts_audio == NULL) {
    ESP_LOGE(TAG, "Failed to allocate buffers");
    return ESP_ERR_NO_MEM;
  }

  /* Initialize sub-modules */
  esp_err_t err;

  err = audio_processor_init();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init audio processor");
    return err;
  }

  err = ai_stt_init();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init STT");
    return err;
  }

  err = ai_llm_init();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init LLM");
    return err;
  }

  err = ai_tts_init();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init TTS");
    return err;
  }

  s_initialized = true;
  ESP_LOGI(TAG, "AI Pipeline initialized");

  return ESP_OK;
}

esp_err_t ai_pipeline_start(void) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  if (s_running) {
    ESP_LOGW(TAG, "Pipeline already running");
    return ESP_OK;
  }

  /* Reset state */
  audio_processor_reset();
  ai_llm_reset_conversation();

  s_running = true;

  /* Create pipeline task */
  BaseType_t ret =
      xTaskCreate(pipeline_task, "ai_pipeline", PIPELINE_TASK_STACK_SIZE, NULL,
                  PIPELINE_TASK_PRIORITY, &s_pipeline_task);

  if (ret != pdPASS) {
    ESP_LOGE(TAG, "Failed to create pipeline task");
    s_running = false;
    return ESP_FAIL;
  }

  /* Start listening */
  audio_processor_set_format(s_sample_rate, s_is_msbc);
  audio_processor_start_recording(audio_ready_callback);
  notify_state(AI_PIPELINE_LISTENING, "Call started, listening...");

  ESP_LOGI(TAG, "AI Pipeline started");
  return ESP_OK;
}

void ai_pipeline_stop(void) {
  if (!s_running) {
    return;
  }

  ESP_LOGI(TAG, "Stopping AI Pipeline");

  s_running = false;

  /* Wait for task to finish */
  if (s_pipeline_task) {
    vTaskDelay(pdMS_TO_TICKS(200)); /* Give task time to exit */
    s_pipeline_task = NULL;
  }

  /* Cleanup */
  audio_processor_stop_recording();
  audio_processor_reset();
  ai_llm_reset_conversation();

  notify_state(AI_PIPELINE_IDLE, "Call ended");

  ESP_LOGI(TAG, "AI Pipeline stopped");
}

ai_pipeline_state_t ai_pipeline_get_state(void) {
  ai_pipeline_state_t state;
  xSemaphoreTake(s_state_mutex, portMAX_DELAY);
  state = s_state;
  xSemaphoreGive(s_state_mutex);
  return state;
}

void ai_pipeline_feed_audio(const uint8_t *data, size_t len) {
  if (!s_running) {
    return;
  }

  audio_processor_feed_audio(data, len);
}

size_t ai_pipeline_get_audio(uint8_t *data, size_t len) {
  /* Don't check s_running - we want to drain remaining audio even after stop */
  return audio_processor_get_playback_data(data, len);
}

bool ai_pipeline_has_audio(void) { return audio_processor_has_playback_data(); }

void ai_pipeline_register_callback(ai_pipeline_event_cb_t cb) {
  s_event_cb = cb;
}

void ai_pipeline_set_audio_format(uint32_t sample_rate, bool is_msbc) {
  s_sample_rate = sample_rate;
  s_is_msbc = is_msbc;
  audio_processor_set_format(sample_rate, is_msbc);
  ESP_LOGI(TAG, "Audio format set: %lu Hz, %s", (unsigned long)sample_rate,
           is_msbc ? "mSBC" : "CVSD");
}
