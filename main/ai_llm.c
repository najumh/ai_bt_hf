/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include "ai_llm.h"
#include "ai_config.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_system.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "AI_LLM";

/* Chat API endpoint */
#define CHAT_API_URL AI_OPENAI_BASE_URL "/chat/completions"

/* Maximum conversation history messages */
#define MAX_HISTORY_MESSAGES 10

/* Conversation history */
typedef struct {
  char role[16];
  char *content;
} message_t;

static message_t s_history[MAX_HISTORY_MESSAGES];
static int s_history_count = 0;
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

esp_err_t ai_llm_init(void) {
  if (s_initialized) {
    return ESP_OK;
  }

  s_response_buffer = (char *)malloc(AI_HTTP_BUFFER_SIZE);
  if (s_response_buffer == NULL) {
    ESP_LOGE(TAG, "Failed to allocate response buffer");
    return ESP_ERR_NO_MEM;
  }

  memset(s_history, 0, sizeof(s_history));
  s_history_count = 0;

  s_initialized = true;
  ESP_LOGI(TAG, "LLM module initialized");
  return ESP_OK;
}

void ai_llm_reset_conversation(void) {
  /* Free any allocated content */
  for (int i = 0; i < s_history_count; i++) {
    if (s_history[i].content) {
      free(s_history[i].content);
      s_history[i].content = NULL;
    }
  }
  s_history_count = 0;
  ESP_LOGI(TAG, "Conversation reset");
}

void ai_llm_add_message(const char *role, const char *content) {
  if (!s_initialized || role == NULL || content == NULL) {
    return;
  }

  /* If history is full, remove oldest message (after system) */
  if (s_history_count >= MAX_HISTORY_MESSAGES) {
    if (s_history[0].content) {
      free(s_history[0].content);
    }
    memmove(&s_history[0], &s_history[1],
            sizeof(message_t) * (MAX_HISTORY_MESSAGES - 1));
    s_history_count--;
  }

  /* Add new message */
  strncpy(s_history[s_history_count].role, role, sizeof(s_history[0].role) - 1);
  s_history[s_history_count].content = strdup(content);
  s_history_count++;
}

esp_err_t ai_llm_chat(const char *user_message, char *response,
                      size_t response_len) {
  if (!s_initialized) {
    return ESP_ERR_INVALID_STATE;
  }

  if (user_message == NULL || response == NULL || response_len == 0) {
    return ESP_ERR_INVALID_ARG;
  }

  const ai_config_t *config = ai_config_get();
  if (config->openai_api_key[0] == '\0') {
    ESP_LOGE(TAG, "OpenAI API key not configured");
    return ESP_ERR_INVALID_STATE;
  }

  ESP_LOGI(TAG, "Sending to LLM: %s", user_message);

  /* Add user message to history */
  ai_llm_add_message("user", user_message);

  /* Build JSON request */
  cJSON *root = cJSON_CreateObject();
  cJSON_AddStringToObject(root, "model", AI_LLM_MODEL);

  cJSON *messages = cJSON_CreateArray();

  /* Add system prompt */
  cJSON *system_msg = cJSON_CreateObject();
  cJSON_AddStringToObject(system_msg, "role", "system");
  cJSON_AddStringToObject(system_msg, "content", AI_SYSTEM_PROMPT);
  cJSON_AddItemToArray(messages, system_msg);

  /* Add conversation history */
  for (int i = 0; i < s_history_count; i++) {
    if (s_history[i].content) {
      cJSON *msg = cJSON_CreateObject();
      cJSON_AddStringToObject(msg, "role", s_history[i].role);
      cJSON_AddStringToObject(msg, "content", s_history[i].content);
      cJSON_AddItemToArray(messages, msg);
    }
  }

  cJSON_AddItemToObject(root, "messages", messages);
  cJSON_AddNumberToObject(root, "max_tokens",
                          256); /* Keep responses short for voice */
  cJSON_AddNumberToObject(root, "temperature", 0.7);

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

  /* Debug: log that we have a key (don't log the actual key) */
  ESP_LOGI(TAG, "API key length: %d chars",
           (int)strlen(config->openai_api_key));

  /* Reset response buffer */
  s_response_len = 0;
  memset(s_response_buffer, 0, AI_HTTP_BUFFER_SIZE);

  /* Log free heap before HTTP call */
  ESP_LOGI(TAG, "Free heap before HTTP: %lu bytes",
           (unsigned long)esp_get_free_heap_size());

  /* Configure HTTP client - use URL for simpler configuration */
  esp_http_client_config_t http_config = {
      .url = "https://api.openai.com/v1/chat/completions",
      .method = HTTP_METHOD_POST,
      .event_handler = http_event_handler,
      .timeout_ms = AI_HTTP_TIMEOUT_MS,
      .buffer_size = 1024,
      .buffer_size_tx = 512,
      .transport_type = HTTP_TRANSPORT_OVER_SSL,
      .crt_bundle_attach = esp_crt_bundle_attach,
  };

  esp_http_client_handle_t client = esp_http_client_init(&http_config);
  if (client == NULL) {
    ESP_LOGE(TAG, "Failed to init HTTP client");
    free(json_body);
    return ESP_FAIL;
  }

  /* Set headers */
  esp_err_t header_err =
      esp_http_client_set_header(client, "Authorization", auth_header);
  ESP_LOGI(TAG, "Set Authorization header: %s",
           header_err == ESP_OK ? "OK" : "FAILED");

  esp_http_client_set_header(client, "Content-Type", "application/json");
  esp_http_client_set_post_field(client, json_body, strlen(json_body));

  esp_err_t err = esp_http_client_perform(client);

  free(json_body);

  int status = esp_http_client_get_status_code(client);
  ESP_LOGI(TAG, "HTTP response code: %d, err: %s", status,
           esp_err_to_name(err));

  /* Log response for debugging */
  if (s_response_len > 0) {
    ESP_LOGI(TAG, "Response body: %.200s", s_response_buffer);
  }

  if (err == ESP_OK && status == 200) {
    /* Parse JSON response */
    cJSON *resp_root = cJSON_Parse(s_response_buffer);
    if (resp_root != NULL) {
      cJSON *choices = cJSON_GetObjectItem(resp_root, "choices");
      if (choices && cJSON_IsArray(choices) &&
          cJSON_GetArraySize(choices) > 0) {
        cJSON *first_choice = cJSON_GetArrayItem(choices, 0);
        cJSON *message = cJSON_GetObjectItem(first_choice, "message");
        if (message) {
          cJSON *content = cJSON_GetObjectItem(message, "content");
          if (content && cJSON_IsString(content)) {
            strncpy(response, content->valuestring, response_len - 1);
            response[response_len - 1] = '\0';

            /* Add assistant response to history */
            ai_llm_add_message("assistant", content->valuestring);

            ESP_LOGI(TAG, "LLM response: %s", response);
          } else {
            ESP_LOGE(TAG, "No content in message");
            err = ESP_FAIL;
          }
        } else {
          ESP_LOGE(TAG, "No message in choice");
          err = ESP_FAIL;
        }
      } else {
        ESP_LOGE(TAG, "No choices in response");
        err = ESP_FAIL;
      }
      cJSON_Delete(resp_root);
    } else {
      ESP_LOGE(TAG, "Failed to parse JSON response: %s", s_response_buffer);
      err = ESP_FAIL;
    }
  } else {
    ESP_LOGE(TAG, "HTTP error %d: %s", status, s_response_buffer);
    err = ESP_FAIL;
  }

  esp_http_client_cleanup(client);

  return err;
}
