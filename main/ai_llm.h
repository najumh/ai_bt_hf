/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#ifndef AI_LLM_H
#define AI_LLM_H

#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize LLM module
 * @return ESP_OK on success
 */
esp_err_t ai_llm_init(void);

/**
 * @brief Send message to OpenAI Chat API and get response
 * @param user_message User's message (from STT)
 * @param response Output buffer for LLM response
 * @param response_len Size of output buffer
 * @return ESP_OK on success
 */
esp_err_t ai_llm_chat(const char *user_message, char *response,
                      size_t response_len);

/**
 * @brief Reset conversation history (for new call)
 */
void ai_llm_reset_conversation(void);

/**
 * @brief Add a message to conversation history
 * @param role "user" or "assistant"
 * @param content Message content
 */
void ai_llm_add_message(const char *role, const char *content);

#ifdef __cplusplus
}
#endif

#endif /* AI_LLM_H */
