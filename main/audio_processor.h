/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AUDIO_PROCESSOR_H
#define AUDIO_PROCESSOR_H

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Audio processor state
 */
typedef enum {
  AUDIO_STATE_IDLE = 0,
  AUDIO_STATE_RECORDING,
  AUDIO_STATE_PLAYING
} audio_state_t;

/**
 * @brief Audio format information
 */
typedef struct {
  uint32_t sample_rate; /* 8000 for CVSD, 16000 for mSBC */
  uint8_t bits_per_sample;
  uint8_t channels;
  bool is_msbc; /* true if using mSBC codec */
} audio_format_t;

/**
 * @brief Callback when recording buffer is ready for processing
 * @param data Audio data buffer
 * @param len Length of audio data in bytes
 */
typedef void (*audio_buffer_ready_cb_t)(const uint8_t *data, size_t len);

/**
 * @brief Initialize audio processor
 * @return ESP_OK on success
 */
esp_err_t audio_processor_init(void);

/**
 * @brief Deinitialize audio processor
 */
void audio_processor_deinit(void);

/**
 * @brief Start recording audio from HFP
 * @param cb Callback when buffer is ready
 * @return ESP_OK on success
 */
esp_err_t audio_processor_start_recording(audio_buffer_ready_cb_t cb);

/**
 * @brief Stop recording audio
 */
void audio_processor_stop_recording(void);

/**
 * @brief Get pointer to recorded audio buffer
 * @param data Pointer to receive buffer address
 * @param len Pointer to receive buffer length
 * @return ESP_OK on success
 */
esp_err_t audio_processor_get_recorded_audio(const uint8_t **data, size_t *len);

/**
 * @brief Feed incoming audio data from HFP
 * @param data Audio data
 * @param len Length of data
 */
void audio_processor_feed_audio(const uint8_t *data, size_t len);

/**
 * @brief Start playing audio to HFP
 * @param data Audio data to play
 * @param len Length of data
 * @return ESP_OK on success
 */
esp_err_t audio_processor_play_audio(const uint8_t *data, size_t len);

/**
 * @brief Get audio data to send to HFP (called by audio callback)
 * @param data Buffer to fill with audio data
 * @param len Length of buffer
 * @return Actual bytes copied
 */
size_t audio_processor_get_playback_data(uint8_t *data, size_t len);

/**
 * @brief Check if there's audio to play
 * @return true if playback buffer has data
 */
bool audio_processor_has_playback_data(void);

/**
 * @brief Set audio format based on HFP connection
 * @param sample_rate Sample rate (8000 or 16000)
 * @param is_msbc Whether mSBC codec is used
 */
void audio_processor_set_format(uint32_t sample_rate, bool is_msbc);

/**
 * @brief Get current audio format
 * @return Current format settings
 */
const audio_format_t *audio_processor_get_format(void);

/**
 * @brief Get current state
 * @return Current state
 */
audio_state_t audio_processor_get_state(void);

/**
 * @brief Reset audio processor (clear buffers)
 */
void audio_processor_reset(void);

/**
 * @brief Check for end of speech (simple VAD)
 * @param silence_ms Milliseconds of silence to detect
 * @return true if silence detected
 */
bool audio_processor_detect_silence(uint32_t silence_ms);

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_PROCESSOR_H */
