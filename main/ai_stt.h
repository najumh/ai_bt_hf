/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AI_STT_H
#define AI_STT_H

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize STT module
 * @return ESP_OK on success
 */
esp_err_t ai_stt_init(void);

/**
 * @brief Transcribe audio using OpenAI Whisper API
 * @param audio_data Raw PCM audio data
 * @param audio_len Length of audio data in bytes
 * @param sample_rate Sample rate (8000 or 16000)
 * @param transcript Output buffer for transcribed text
 * @param transcript_len Size of output buffer
 * @return ESP_OK on success
 */
esp_err_t ai_stt_transcribe(const uint8_t *audio_data, size_t audio_len,
                            uint32_t sample_rate, char *transcript,
                            size_t transcript_len);

#ifdef __cplusplus
}
#endif

#endif /* AI_STT_H */
