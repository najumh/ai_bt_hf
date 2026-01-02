# AI-Powered Bluetooth Handsfree Device

> **ESP32-based AI voice assistant that auto-answers phone calls, transcribes speech, gets AI responses from OpenAI, and speaks them back through Bluetooth HFP.**

| Status | Description |
|--------|-------------|
| ✅ Working | STT → LLM → TTS pipeline |
| ⚠️ Disabled | Audio playback (needs ESP32-WROVER) |
| 📦 Hardware | ESP32-WROOM (current), ESP32-WROVER (recommended) |

---

## 🚀 Quick Start (When WROVER Arrives)

### 1. Enable PSRAM
Edit `sdkconfig.defaults` and add:
```
CONFIG_ESP32_SPIRAM_SUPPORT=y
```

### 2. Increase Buffer Sizes
Edit `main/ai_config.h`:
```c
#define AI_AUDIO_BUFFER_SIZE (32 * 1024)  // 32KB with PSRAM
#define AI_HTTP_BUFFER_SIZE (4 * 1024)    // 4KB
#define AI_TEXT_BUFFER_SIZE (2 * 1024)    // 2KB
```

### 3. Re-enable Audio Playback
Edit `main/bt_app_hf.c` (around line 183):
- Remove `#if 0` and `#endif` around the AI audio sending code

### 4. Build & Flash
```bash
idf.py fullclean
idf.py build flash monitor
```

---

## � Critical Configuration (sdkconfig.defaults)

These settings are already configured in `sdkconfig.defaults`:

### Bluetooth HFP with HCI Audio Path
```ini
# Classic Bluetooth enabled (required for HFP)
CONFIG_BT_ENABLED=y
CONFIG_BT_BLE_ENABLED=n
CONFIG_BTDM_CTRL_MODE_BR_EDR_ONLY=y
CONFIG_BT_CLASSIC_ENABLED=y
CONFIG_BT_HFP_ENABLE=y
CONFIG_BT_HFP_CLIENT_ENABLE=y

# vHCI Audio Path - audio goes through Bluedroid for AI processing
CONFIG_BT_HFP_AUDIO_DATA_PATH_HCI=y
CONFIG_BTDM_CTRL_BR_EDR_SCO_DATA_PATH_HCI=y

# External codec for mSBC (16kHz, better quality than CVSD)
CONFIG_BT_HFP_USE_EXTERNAL_CODEC=y
```

### WiFi & HTTPS
```ini
CONFIG_ESP_WIFI_ENABLED=y
CONFIG_ESP_HTTP_CLIENT_ENABLE_HTTPS=y
CONFIG_ESP_TLS_USING_MBEDTLS=y
```

### mbedTLS Memory Optimizations
```ini
# Reduced buffer sizes to save RAM on WROOM
CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096
CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN=2048
CONFIG_MBEDTLS_DYNAMIC_BUFFER=y
CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y
```

### PSRAM (Uncomment for WROVER)
```ini
# CONFIG_ESP32_SPIRAM_SUPPORT=y  # Uncomment this for ESP32-WROVER
```

---

## �📁 Project Structure

### AI Pipeline Files (Added)
| File | Purpose |
|------|---------|
| `main/ai_config.h` | Configuration: API keys, buffer sizes, prompts |
| `main/ai_config.c` | Config initialization |
| `main/ai_stt.c` | Speech-to-Text via OpenAI Whisper |
| `main/ai_llm.c` | LLM chat via GPT-4o-mini |
| `main/ai_tts.c` | Text-to-Speech via OpenAI |
| `main/ai_pipeline.c` | Orchestrates STT → LLM → TTS flow |
| `main/audio_processor.c` | Audio buffering and format handling |
| `main/wifi_manager.c` | WiFi connection management |

### Modified Files
| File | Changes |
|------|---------|
| `main/bt_app_hf.c` | Added AI pipeline integration + audio callbacks |
| `main/CMakeLists.txt` | Added new source files and mbedtls dependency |
| `sdkconfig.defaults` | WiFi, HTTPS, mbedTLS optimizations |

---

## ⚙️ Configuration

Edit `main/ai_config.c`:
```c
#define AI_DEFAULT_WIFI_SSID "YourWiFi"
#define AI_DEFAULT_WIFI_PASSWORD "YourPassword"
#define AI_DEFAULT_OPENAI_API_KEY "sk-proj-your-key-here"
```

---

## 🔧 Challenges Faced & Solutions

### 1. TLS Handshake Failures (-0x7780)
**Problem:** HTTPS connections to OpenAI failing with TLS errors.
**Solution:** Added explicit `.host`, `.port`, `.path` to HTTP config instead of `.url`. Added `esp_crt_bundle_attach` for certificate validation.

### 2. Memory Exhaustion (Heap Corruption)
**Problem:** Crashes during HTTP calls due to low RAM (~37KB free).
**Solution:** Reduced buffer sizes (16KB→8KB audio, 4KB→2KB HTTP). Optimized mbedTLS settings in sdkconfig.

### 3. mSBC Encoder Crashes
**Problem:** `bta_hf_client_sco_data_send_msbc` crashes with "unaccepted data len: 60".
**Solution:** Audio playback disabled temporarily. Root cause: ESP32-WROOM lacks PSRAM for proper mSBC audio buffering.

### 4. ISR-Unsafe Mutex Usage
**Problem:** "Cache disabled but cached memory region accessed" crash.
**Solution:** Made `audio_processor_feed_audio()` and `audio_processor_get_playback_data()` lock-free (no mutex in Bluetooth callback context).

### 5. STT Empty Transcription
**Problem:** Whisper returning empty transcription.
**Solution:** Fallback to "Hello" when empty. Added `audio_processor_get_recorded_audio()` for better audio handoff.

### 6. TTS Buffer Overflow
**Problem:** "Audio buffer overflow, discarding data" spam.
**Solution:** Added `s_receiving_audio` flag to stop buffer writes after HTTP request completes.

---

## 🔌 Hardware Requirements

| Board | PSRAM | Classic BT | Status |
|-------|-------|-----------|--------|
| ESP32-WROOM | ❌ | ✅ | ⚠️ Works but limited (current) |
| **ESP32-WROVER** | ✅ 4-8MB | ✅ | **✅ Recommended** |
| ESP32-S3 | ✅ | ❌ | ❌ No HFP support |
| ESP32-C3/C6 | ❌ | ❌ | ❌ No Classic BT |

**Recommended board:** [ESP32-DevKitC-VIE on Amazon AU](https://www.amazon.com.au/gp/product/B087TF2L27)

---

## 📊 Current Memory Usage (WROOM)

```
Free heap before LLM: ~79-80KB
Audio buffer: 8KB (record) + 8KB (playback)
HTTP buffer: 2KB
Text buffer: 1KB
```

**With WROVER PSRAM:** Can increase to 32KB+ audio buffers.

---

## 🔄 Architecture Flow

```
┌─────────────┐     Bluetooth HFP      ┌─────────────┐
│    Phone    │ ◄──────────────────────►│    ESP32    │
└─────────────┘    (mSBC Audio)        └──────┬──────┘
                                              │ WiFi
                                              ▼
                                        ┌───────────┐
                                        │  OpenAI   │
                                        │ Whisper   │──► STT
                                        │ GPT-4o-mini│──► LLM
                                        │ TTS       │──► Speech
                                        └───────────┘
```

---

## 📋 TODO (When WROVER Arrives)

- [ ] Enable PSRAM in config
- [ ] Increase buffer sizes
- [ ] Re-enable audio playback in `bt_app_hf.c`
- [ ] Test full audio round-trip
- [ ] Fine-tune silence detection timing
- [ ] Add conversation history limit

---

## 🧪 Testing

1. Build and flash: `idf.py build flash monitor`
2. Device appears as "AI Handsfree"
3. Connect phone via Bluetooth
4. Call the connected phone
5. ESP32 auto-answers and processes speech
6. Observe STT → LLM → TTS in logs

---

## 📚 Original ESP-IDF HFP Example

This project is based on the ESP-IDF Hands-Free Client example. Original documentation below:

<details>
<summary>Click to expand original README</summary>

### Hardware Required
ESP32 development board connected to a smartphone or another ESP32 with HFP-AG.

### Data Path
- **PCM**: Audio via GPIO pins to I2S speaker
- **vHCI**: Audio through Bluedroid to application layer (used by this project)

### Codec Choice
- **CVSD**: Default, hardware codec
- **mSBC**: Better quality, software codec in Bluedroid (used by this project)

### Build and Flash
```bash
idf.py -p PORT flash monitor
```

### Commands
- `con` - Connect to AG device
- `dis` - Disconnect
- `cona` - Connect audio
- `disa` - Disconnect audio
- `ac` - Answer call
- `rc` - Reject call
- `d <num>` - Dial number

</details>

---

## 📱 Device Behavior

| Feature | Setting |
|---------|---------|
| Bluetooth Name | "ESP_HFP_HF" (discoverable) |
| Auto-Answer | ✅ Enabled - answers all incoming calls |
| Audio Codec | mSBC (16kHz) preferred, CVSD (8kHz) fallback |
| Audio Format | 16-bit signed PCM, mono |

---

## 🌐 OpenAI API Endpoints Used

| Service | Endpoint | Model |
|---------|----------|-------|
| STT | `api.openai.com/v1/audio/transcriptions` | whisper-1 |
| LLM | `api.openai.com/v1/chat/completions` | gpt-4o-mini |
| TTS | `api.openai.com/v1/audio/speech` | tts-1, voice: alloy |

**API Key:** Stored in `main/ai_config.c` (hardcoded for now)

---

## 📊 Important Log Messages

When debugging, look for these key log entries:

```
✅ Success indicators:
I (xxxx) AI_STT: Transcription: <your speech>
I (xxxx) AI_LLM: LLM response: <AI response>
I (xxxx) AI_TTS: TTS synthesis complete: XXXX bytes
I (xxxx) AUDIO_PROC: Playback started, XXXX bytes

⚠️ Warning indicators:
W (xxxx) AI_TTS: Audio buffer full, truncating
W (xxxx) BT_APPL: bta_hf_client_sco_data_send_msbc, unaccepted data len

❌ Error indicators:
E (xxxx) esp-tls: Failed to open new connection  → WiFi/network issue
E (xxxx) AI_LLM: HTTP error  → API call failed
Guru Meditation Error  → Memory crash (needs WROVER)
```

---

## 📁 Custom Partition Table

File: `partitions.csv`
- Larger app partition for AI code + TLS libraries
- NVS partition for configuration storage

---

## 📞 Support

For issues with this AI integration, check the logs for:
- Memory errors → Need WROVER with PSRAM
- WiFi timeouts → Check network connectivity
- STT empty → Speak louder/clearer, check audio quality