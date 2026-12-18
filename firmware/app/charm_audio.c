#include "charm_audio.h"
#include "../board_config.h"
#include <string.h>

#define LOOPBACK_MAX_SAMPLES (CHARM_AUDIO_SAMPLE_RATE_HZ * CHARM_LOOPBACK_MAX_SEC)

/* Compact 64-entry quarter-wave sine LUT (0..pi/2 scaled to 0..32767) -> 128 bytes ROM */
static const int16_t k_sin_q[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

static int16_t fast_sin_u8(uint8_t phase) {
    uint8_t quad = phase >> 6;
    uint8_t idx  = phase & 0x3F;
    switch (quad) {
        case 0:  return  k_sin_q[idx];
        case 1:  return  k_sin_q[64 - idx];
        case 2:  return (int16_t)(-k_sin_q[idx]);
        default: return (int16_t)(-k_sin_q[64 - idx]);
    }
}

static uint32_t isqrt32(uint32_t x) {
    uint32_t res = 0;
    uint32_t bit = 1UL << 30;
    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

typedef struct {
    const charm_hal_t *hal;
    bool     speaker_ready;
    bool     mic_ready;
    bool     mic_muted;
    bool     echo_enabled;

    bool     is_recording;
    bool     is_playing;
    bool     vad_active;
    bool     speech_detected_in_turn;

    uint8_t  mic_rms;
    uint8_t  spk_rms;
    uint16_t noise_floor_q8; /* Fixed-point Q8 noise floor in 0..100 scale */
    uint8_t  eq_bands[5];

    /* 1st-order filter state for 5-band voice-reactive equalizer */
    int32_t  lp_slow;
    int32_t  lp_mid;
    int32_t  lp_fast;
    int32_t  prev_sample;

    uint32_t listen_started_ms;
    uint32_t last_speech_ms;
    uint32_t vad_hold_until_ms;

    /* Loopback PCM buffer (16 kHz mono int16_t) */
    int16_t  loopback_buf[LOOPBACK_MAX_SAMPLES];
    size_t   loopback_len;
    size_t   loopback_play_pos;
} charm_audio_ctx_t;

static charm_audio_ctx_t s_aud;

/* Convert raw PCM RMS (0..32767) into a responsive 0..100 visual meter */
static uint8_t pcm_rms_to_pct(uint32_t rms_raw) {
    if (rms_raw < 120) return 0;
    /* Compress dynamic range gently with sqrt so conversational speech sits around 35..85 */
    uint32_t sq = isqrt32(rms_raw * 64U); /* rms=1000 -> ~252, rms=6000 -> ~619 */
    uint32_t pct = (sq > 80) ? ((sq - 80) * 100U) / 560U : 0;
    if (pct > 100) pct = 100;
    return (uint8_t)pct;
}

static uint8_t smooth_u8(uint8_t cur, uint8_t tgt) {
    if (tgt > cur) {
        /* Snappy attack */
        return (uint8_t)(cur + ((tgt - cur + 1) / 2));
    }
    /* Smooth decay */
    return (uint8_t)(cur - ((cur - tgt + 3) / 4));
}

/* Analyze a chunk of 16 kHz mono PCM into overall RMS + 5 frequency-shaped bands */
static uint8_t analyze_pcm_frame(const int16_t *pcm, size_t n, uint8_t out_bands[5]) {
    if (!pcm || n == 0) return 0;

    uint64_t sum_sq = 0;
    uint64_t b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0;

    for (size_t i = 0; i < n; i++) {
        int32_t x = pcm[i];
        sum_sq += (uint64_t)(x * x);

        /* Ultra-cheap 1st-order integer filter bank (ESP32 zero-FPU friendly) */
        s_aud.lp_slow += (x - s_aud.lp_slow) >> 4; /* ~160 Hz */
        s_aud.lp_mid  += (x - s_aud.lp_mid)  >> 2; /* ~650 Hz */
        s_aud.lp_fast += (x - s_aud.lp_fast) >> 1; /* ~1.6 kHz */
        int32_t diff = x - s_aud.prev_sample;      /* high-pass > 2.5 kHz */
        s_aud.prev_sample = x;

        int32_t sub0 = s_aud.lp_slow;
        int32_t sub1 = s_aud.lp_mid - s_aud.lp_slow;
        int32_t sub2 = s_aud.lp_fast - s_aud.lp_mid;
        int32_t sub3 = x - s_aud.lp_fast;
        int32_t sub4 = diff;

        b0 += (uint64_t)(sub0 < 0 ? -sub0 : sub0);
        b1 += (uint64_t)(sub1 < 0 ? -sub1 : sub1);
        b2 += (uint64_t)(sub2 < 0 ? -sub2 : sub2);
        b3 += (uint64_t)(sub3 < 0 ? -sub3 : sub3);
        b4 += (uint64_t)(sub4 < 0 ? -sub4 : sub4);
    }

    uint32_t rms = isqrt32((uint32_t)(sum_sq / n));
    uint8_t  rms_pct = pcm_rms_to_pct(rms);

    /* Map 5 sub-band average magnitudes to 0..100 with voice-balanced weighting */
    const uint32_t gains[5] = { 165, 190, 210, 220, 175 };
    uint64_t avgs[5] = { b0 / n, b1 / n, b2 / n, b3 / n, b4 / n };
    for (int k = 0; k < 5; k++) {
        uint32_t val = (uint32_t)((avgs[k] * gains[k]) / 100U);
        uint8_t  pct = pcm_rms_to_pct(val);
        out_bands[k] = smooth_u8(out_bands[k], pct);
    }

    return rms_pct;
}

/* Push a synthesized swept sine tone with smooth attack/release into speaker HAL */
static void push_tone(uint32_t f_start_hz, uint32_t f_end_hz, uint32_t dur_ms, uint16_t amp) {
    if (!s_aud.speaker_ready || !s_aud.hal || !s_aud.hal->audio.write_speaker_pcm) return;

    uint32_t total = (CHARM_AUDIO_SAMPLE_RATE_HZ * dur_ms) / 1000U;
    if (total == 0) return;

    int16_t chunk[CHARM_AUDIO_FRAME_SAMPLES];
    uint32_t phase_q16 = 0; /* Top 8 bits index 0..255 sine wave */
    uint32_t fade_len = total / 5U;
    if (fade_len < 32U) fade_len = 32U;

    uint32_t idx = 0;
    while (idx < total) {
        size_t n = total - idx;
        if (n > CHARM_AUDIO_FRAME_SAMPLES) n = CHARM_AUDIO_FRAME_SAMPLES;

        for (size_t i = 0; i < n; i++, idx++) {
            int32_t freq = (int32_t)f_start_hz +
                           (((int32_t)f_end_hz - (int32_t)f_start_hz) * (int32_t)idx) / (int32_t)total;
            if (freq < 60) freq = 60;

            /* phase_q16 wraps modulo (256 << 16) = 16,777,216 */
            uint32_t inc = (uint32_t)(((uint64_t)(uint32_t)freq << 24) / CHARM_AUDIO_SAMPLE_RATE_HZ);
            phase_q16 = (phase_q16 + inc) & 0x00FFFFFFU;
            uint8_t p8 = (uint8_t)(phase_q16 >> 16);

            /* Smooth linear attack + exponential-ish decay envelope */
            uint32_t env = 256U;
            if (idx < fade_len) {
                env = (idx * 256U) / fade_len;
            } else if (idx > total - fade_len) {
                env = ((total - idx) * 256U) / fade_len;
            }

            int32_t s = fast_sin_u8(p8);
            s = (s * (int32_t)amp) >> 15;
            s = (s * (int32_t)env) >> 8;
            chunk[i] = (int16_t)s;
        }
        s_aud.hal->audio.write_speaker_pcm(chunk, n, s_aud.hal->user_ctx);
    }
}

void charm_audio_init(const charm_hal_t *hal) {
    memset(&s_aud, 0, sizeof(s_aud));
    s_aud.hal = hal;
    s_aud.echo_enabled = true;
    s_aud.noise_floor_q8 = 8U << 8;

    if (!hal) return;

    if (hal->audio.start_speaker) {
        s_aud.speaker_ready = hal->audio.start_speaker(CHARM_AUDIO_SAMPLE_RATE_HZ, hal->user_ctx);
    }
    if (hal->audio.start_mic) {
        s_aud.mic_ready = hal->audio.start_mic(CHARM_AUDIO_SAMPLE_RATE_HZ, hal->user_ctx);
    }

    if (hal->log_line) {
        if (s_aud.mic_ready && s_aud.speaker_ready) {
            hal->log_line("CHARM_AUD", "Audio HAL ready (16 kHz mono mic + speaker)", hal->user_ctx);
        } else if (s_aud.speaker_ready) {
            hal->log_line("CHARM_AUD", "Audio HAL ready (speaker only; mic unavailable)", hal->user_ctx);
        } else {
            hal->log_line("CHARM_AUD", "Audio HAL inactive (headless / no audio device)", hal->user_ctx);
        }
    }
}

void charm_audio_play_chime(charm_chime_id_t chime) {
    if (!s_aud.speaker_ready) return;
    switch (chime) {
        case CHARM_CHIME_UNLOCK:
            push_tone(523, 523, 65, 5200);
            push_tone(784, 784, 105, 6200);
            break;
        case CHARM_CHIME_LOCK:
            push_tone(392, 262, 70, 4200);
            break;
        case CHARM_CHIME_LISTEN_START:
            push_tone(659, 880, 75, 5600);
            break;
        case CHARM_CHIME_LISTEN_END:
            push_tone(784, 587, 70, 4800);
            break;
        case CHARM_CHIME_POP:
            push_tone(420, 1040, 52, 6000);
            break;
        default:
            break;
    }
}

void charm_audio_begin_listen(uint32_t now_ms) {
    s_aud.is_playing = false;
    s_aud.loopback_len = 0;
    s_aud.loopback_play_pos = 0;
    s_aud.is_recording = s_aud.mic_ready && !s_aud.mic_muted;
    s_aud.speech_detected_in_turn = false;
    s_aud.listen_started_ms = now_ms;
    s_aud.last_speech_ms = now_ms;

    charm_audio_play_chime(CHARM_CHIME_LISTEN_START);
}

void charm_audio_end_listen(void) {
    s_aud.is_recording = false;
    charm_audio_play_chime(CHARM_CHIME_LISTEN_END);
}

bool charm_audio_begin_playback(void) {
    if (!s_aud.speaker_ready || !s_aud.echo_enabled || s_aud.loopback_len < CHARM_AUDIO_FRAME_SAMPLES * 4U) {
        s_aud.is_playing = false;
        return false;
    }
    s_aud.loopback_play_pos = 0;
    s_aud.is_playing = true;
    return true;
}

void charm_audio_stop_playback(void) {
    s_aud.is_playing = false;
    s_aud.loopback_play_pos = 0;
    s_aud.spk_rms = 0;
}

void charm_audio_set_muted(bool muted) {
    s_aud.mic_muted = muted;
    if (muted) {
        s_aud.is_recording = false;
        s_aud.mic_rms = 0;
        s_aud.vad_active = false;
    }
}

bool charm_audio_is_muted(void) {
    return s_aud.mic_muted;
}

void charm_audio_set_echo_enabled(bool enabled) {
    s_aud.echo_enabled = enabled;
    if (!enabled) {
        charm_audio_stop_playback();
    }
}

bool charm_audio_is_echo_enabled(void) {
    return s_aud.echo_enabled;
}

bool charm_audio_vad_end_of_speech(uint32_t now_ms, uint32_t silence_ms) {
    if (!s_aud.mic_ready || s_aud.mic_muted) return false;
    if (!s_aud.speech_detected_in_turn) return false;
    if (s_aud.vad_active) return false;
    return (now_ms - s_aud.last_speech_ms) >= silence_ms;
}

void charm_audio_tick(uint32_t now_ms) {
    if (!s_aud.hal) return;

    /* 1. Drain live microphone frames (up to 4 frames = 80 ms per tick) */
    if (s_aud.mic_ready && s_aud.hal->audio.read_mic_pcm) {
        int16_t pcm[CHARM_AUDIO_FRAME_SAMPLES];
        uint8_t latest_bands[5];
        memcpy(latest_bands, s_aud.eq_bands, sizeof(latest_bands));

        bool got_audio = false;
        for (int iter = 0; iter < 4; iter++) {
            size_t got = s_aud.hal->audio.read_mic_pcm(pcm, CHARM_AUDIO_FRAME_SAMPLES, s_aud.hal->user_ctx);
            if (got == 0) break;
            got_audio = true;

            if (s_aud.mic_muted) {
                continue;
            }

            uint8_t raw_rms = analyze_pcm_frame(pcm, got, latest_bands);
            s_aud.mic_rms = smooth_u8(s_aud.mic_rms, raw_rms);

            /* Adaptive noise floor + VAD hysteresis */
            uint8_t floor_pct = (uint8_t)(s_aud.noise_floor_q8 >> 8);
            uint8_t threshold = (uint8_t)(floor_pct + 11U);
            if (threshold < 16U) threshold = 16U;
            if (threshold > 55U) threshold = 55U;

            if (raw_rms >= threshold) {
                s_aud.vad_active = true;
                s_aud.vad_hold_until_ms = now_ms + 240U;
                s_aud.last_speech_ms = now_ms;
                if (s_aud.is_recording && (now_ms - s_aud.listen_started_ms > 180U)) {
                    s_aud.speech_detected_in_turn = true;
                }
            } else {
                if (now_ms > s_aud.vad_hold_until_ms) {
                    s_aud.vad_active = false;
                    /* Slowly track ambient room noise when silent */
                    int32_t target_q8 = (int32_t)raw_rms << 8;
                    int32_t cur_q8    = (int32_t)s_aud.noise_floor_q8;
                    cur_q8 += (target_q8 - cur_q8) >> 5;
                    if (cur_q8 < (2 << 8))  cur_q8 = (2 << 8);
                    if (cur_q8 > (32 << 8)) cur_q8 = (32 << 8);
                    s_aud.noise_floor_q8 = (uint16_t)cur_q8;
                }
            }

            /* Record into loopback PCM buffer during LISTENING (skip first 150ms chime tail) */
            if (s_aud.is_recording && (now_ms - s_aud.listen_started_ms >= 150U)) {
                size_t space = LOOPBACK_MAX_SAMPLES - s_aud.loopback_len;
                size_t to_copy = (got < space) ? got : space;
                if (to_copy > 0) {
                    memcpy(&s_aud.loopback_buf[s_aud.loopback_len], pcm, to_copy * sizeof(int16_t));
                    s_aud.loopback_len += to_copy;
                }
            }
        }

        if (got_audio && !s_aud.is_playing && !s_aud.mic_muted) {
            memcpy(s_aud.eq_bands, latest_bands, sizeof(latest_bands));
        } else if (!got_audio && !s_aud.is_playing) {
            s_aud.mic_rms = smooth_u8(s_aud.mic_rms, 0);
        }
    }

    /* 2. Stream loopback playback to speaker HAL during SPEAKING */
    if (s_aud.is_playing && s_aud.speaker_ready && s_aud.hal->audio.write_speaker_pcm) {
        size_t buffered = 0;
        if (s_aud.hal->audio.speaker_buffered_samples) {
            buffered = s_aud.hal->audio.speaker_buffered_samples(s_aud.hal->user_ctx);
        }

        /* Keep ~80 ms queued ahead in speaker ring buffer for click-free playback */
        while (s_aud.loopback_play_pos < s_aud.loopback_len && buffered < (CHARM_AUDIO_FRAME_SAMPLES * 4U)) {
            size_t rem = s_aud.loopback_len - s_aud.loopback_play_pos;
            size_t chunk_n = (rem > CHARM_AUDIO_FRAME_SAMPLES) ? CHARM_AUDIO_FRAME_SAMPLES : rem;
            const int16_t *src = &s_aud.loopback_buf[s_aud.loopback_play_pos];

            size_t written = s_aud.hal->audio.write_speaker_pcm(src, chunk_n, s_aud.hal->user_ctx);
            if (written == 0) break;

            uint8_t spk_pct = analyze_pcm_frame(src, written, s_aud.eq_bands);
            s_aud.spk_rms = smooth_u8(s_aud.spk_rms, spk_pct);

            s_aud.loopback_play_pos += written;
            buffered += written;
        }

        if (s_aud.loopback_play_pos >= s_aud.loopback_len && buffered == 0) {
            s_aud.is_playing = false;
            s_aud.spk_rms = 0;
        }
    } else {
        s_aud.spk_rms = smooth_u8(s_aud.spk_rms, 0);
    }
}

void charm_audio_get_status(charm_audio_status_t *out) {
    if (!out) return;
    out->mic_available           = s_aud.mic_ready;
    out->mic_muted               = s_aud.mic_muted;
    out->echo_enabled            = s_aud.echo_enabled;
    out->vad_active              = s_aud.vad_active;
    out->speech_detected_in_turn = s_aud.speech_detected_in_turn;
    out->is_recording            = s_aud.is_recording;
    out->is_playing              = s_aud.is_playing;
    out->mic_rms                 = s_aud.mic_rms;
    out->spk_rms                 = s_aud.spk_rms;
    out->noise_floor             = (uint8_t)(s_aud.noise_floor_q8 >> 8);
    out->recorded_samples        = (uint32_t)s_aud.loopback_len;
    out->last_speech_ms          = s_aud.last_speech_ms;
    out->listen_started_ms       = s_aud.listen_started_ms;
    memcpy(out->eq_bands, s_aud.eq_bands, sizeof(out->eq_bands));
}
