idf_component_register(SRCS "app_hf_msg_set.c"
                            "bt_app_core.c"
                            "bt_app_hf.c"
                            "gpio_pcm_config.c"
                            "bt_app_pbac.c"
                            "main.c"
                            "ai_config.c"
                            "wifi_manager.c"
                            "audio_processor.c"
                            "ai_stt.c"
                            "ai_llm.c"
                            "ai_tts.c"
                            "ai_pipeline.c"
                    PRIV_REQUIRES bt nvs_flash esp_driver_gpio console esp_ringbuf
                                  esp_wifi esp_http_client esp_netif json mbedtls
                    INCLUDE_DIRS ".")


