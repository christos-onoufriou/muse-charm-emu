#ifndef CHARM_AUDIO_HAL_H
#define CHARM_AUDIO_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Muse Charm Portable Audio HAL
 * -----------------------------
 * Standard embedded voice format: 16 kHz, 16-bit signed linear PCM, mono.
 * 20 ms frame = 320 samples (640 bytes) — matches ESP-SR, Opus, Gemini Live,
 * OpenAI Realtime, and Whisper without resampling.
 *
 * Platform mappings:
 *   - macOS: targets/macos/macos_audio.c  (AudioToolbox AudioQueue + atomic ring buffers)
 *   - ESP32: targets/esp32/main/main_esp32.c (ESP-IDF driver/i2s_std.h)
 */

#define CHARM_AUDIO_SAMPLE_RATE_HZ  16000U
#define CHARM_AUDIO_CHANNELS        1U
#define CHARM_AUDIO_FRAME_MS        20U
#define CHARM_AUDIO_FRAME_SAMPLES   ((CHARM_AUDIO_SAMPLE_RATE_HZ * CHARM_AUDIO_FRAME_MS) / 1000U) /* 320 */

typedef struct {
    /* Start/stop microphone PCM capture at `sample_rate_hz` (16-bit mono). */
    bool   (*start_mic)(uint32_t sample_rate_hz, void *user_ctx);
    void   (*stop_mic)(void *user_ctx);

    /* Non-blocking read of captured PCM samples from the HAL ring buffer. */
    size_t (*read_mic_pcm)(int16_t *dst, size_t max_samples, void *user_ctx);

    /* Start/stop speaker PCM playback at `sample_rate_hz` (16-bit mono). */
    bool   (*start_speaker)(uint32_t sample_rate_hz, void *user_ctx);
    void   (*stop_speaker)(void *user_ctx);

    /* Non-blocking push of PCM samples into the HAL speaker ring buffer. */
    size_t (*write_speaker_pcm)(const int16_t *src, size_t sample_count, void *user_ctx);

    /* Number of unplayed samples currently queued in the speaker buffer. */
    size_t (*speaker_buffered_samples)(void *user_ctx);

    /* Query whether live microphone capture is actively streaming. */
    bool   (*is_mic_active)(void *user_ctx);
} charm_audio_hal_t;

#ifdef __cplusplus
}
#endif

#endif /* CHARM_AUDIO_HAL_H */
