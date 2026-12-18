#ifndef CHARM_AUDIO_H
#define CHARM_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../hal/charm_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHARM_CHIME_NONE = 0,
    CHARM_CHIME_UNLOCK,
    CHARM_CHIME_LOCK,
    CHARM_CHIME_LISTEN_START,
    CHARM_CHIME_LISTEN_END,
    CHARM_CHIME_POP
} charm_chime_id_t;

typedef struct {
    bool     mic_available;
    bool     mic_muted;
    bool     echo_enabled;
    bool     vad_active;
    bool     speech_detected_in_turn;
    bool     is_recording;
    bool     is_playing;

    uint8_t  mic_rms;         /* 0..100 live microphone envelope */
    uint8_t  spk_rms;         /* 0..100 live speaker playback envelope */
    uint8_t  noise_floor;     /* 0..100 adaptive ambient floor */
    uint8_t  eq_bands[5];     /* 0..100 5-band voice-reactive equalizer */

    uint32_t recorded_samples;
    uint32_t last_speech_ms;
    uint32_t listen_started_ms;
} charm_audio_status_t;

void charm_audio_init(const charm_hal_t *hal);
void charm_audio_tick(uint32_t now_ms);

/* Capture / playback lifecycle driven by charm_state */
void charm_audio_begin_listen(uint32_t now_ms);
void charm_audio_end_listen(void);
bool charm_audio_begin_playback(void);
void charm_audio_stop_playback(void);

/* Procedural 16 kHz PCM UI chimes (zero external audio files) */
void charm_audio_play_chime(charm_chime_id_t chime);

/* User/host controls */
void charm_audio_set_muted(bool muted);
bool charm_audio_is_muted(void);
void charm_audio_set_echo_enabled(bool enabled);
bool charm_audio_is_echo_enabled(void);

/* Telemetry & VAD query */
void charm_audio_get_status(charm_audio_status_t *out);
bool charm_audio_vad_end_of_speech(uint32_t now_ms, uint32_t silence_ms);

#ifdef __cplusplus
}
#endif

#endif /* CHARM_AUDIO_H */
