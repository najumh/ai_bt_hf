/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AI_PIPELINE_H
#define AI_PIPELINE_H

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief AI Pipeline state
 */
typedef enum {
  AI_PIPELINE_IDLE = 0,   /* Waiting for call */
  AI_PIPELINE_LISTENING,  /* Recording caller speech */
  AI_PIPELINE_PROCESSING, /* Processing STT -> LLM -> TTS */
  AI_PIPELINE_SPEAKING,   /* Playing back TTS audio */
  AI_PIPELINE_ERROR       /* Error state */
} ai_pipeline_state_t;

/**
 * @brief Pipeline event callback type
 */
typedef void (*ai_pipeline_event_cb_t)(ai_pipeline_state_t state,
                                       const char *info);

/**
 * @brief Initialize AI pipeline
 * @return ESP_OK on success
 */
esp_err_t ai_pipeline_init(void);

/**
 * @brief Start the AI pipeline (called when call is answered)
 * @return ESP_OK on success
 */
esp_err_t ai_pipeline_start(void);

/**
 * @brief Stop the AI pipeline (called when call ends)
 */
void ai_pipeline_stop(void);

/**
 * @brief Get current pipeline state
 * @return Current state
 */
ai_pipeline_state_t ai_pipeline_get_state(void);

/**
 * @brief Feed incoming audio data from HFP
 * @param data Audio data
 * @param len Length of data
 */
void ai_pipeline_feed_audio(const uint8_t *data, size_t len);

/**
 * @brief Get audio data to send back to HFP
 * @param data Buffer to fill
 * @param len Buffer size
 * @return Bytes copied
 */
size_t ai_pipeline_get_audio(uint8_t *data, size_t len);

/**
 * @brief Check if there's audio to play
 * @return true if audio available
 */
bool ai_pipeline_has_audio(void);

/**
 * @brief Register event callback
 * @param cb Callback function
 */
void ai_pipeline_register_callback(ai_pipeline_event_cb_t cb);

/**
 * @brief Set audio format for current call
 * @param sample_rate 8000 for CVSD, 16000 for mSBC
 * @param is_msbc true if mSBC codec
 */
void ai_pipeline_set_audio_format(uint32_t sample_rate, bool is_msbc);

#ifdef __cplusplus
}
#endif

#endif /* AI_PIPELINE_H */
