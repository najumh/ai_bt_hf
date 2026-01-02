/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AI_TTS_H
#define AI_TTS_H

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize TTS module
 * @return ESP_OK on success
 */
esp_err_t ai_tts_init(void);

/**
 * @brief Convert text to speech using OpenAI TTS API
 * @param text Text to synthesize
 * @param audio_data Output buffer for audio data (PCM)
 * @param audio_len Input: size of buffer, Output: actual audio length
 * @param sample_rate Desired sample rate (8000 or 16000)
 * @return ESP_OK on success
 */
esp_err_t ai_tts_synthesize(const char *text, uint8_t *audio_data,
                            size_t *audio_len, uint32_t sample_rate);

/**
 * @brief Free resources from TTS module
 */
void ai_tts_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* AI_TTS_H */
