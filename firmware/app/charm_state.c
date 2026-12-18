#include "charm_state.h"
#include "charm_audio.h"
#include "../board_config.h"
#include <stddef.h>
#include <stdio.h>

static const charm_theme_palette_t k_themes[CHARM_THEME_COUNT] = {
    [CHARM_THEME_AURORA] = {
        .name          = "Aurora",
        .bg_hex        = 0x070912,
        .surface_hex   = 0x13192B,
        .primary_hex   = 0x38BDF8,
        .secondary_hex = 0x818CF8,
        .eye_hex       = 0xE0F2FE,
        .text_hex      = 0xF8FAFC,
        .muted_hex     = 0x8B9BB8,
    },
    [CHARM_THEME_SOLARIS] = {
        .name          = "Solaris",
        .bg_hex        = 0x0E0812,
        .surface_hex   = 0x211428,
        .primary_hex   = 0xFB7185,
        .secondary_hex = 0xF59E0B,
        .eye_hex       = 0xFEF3C7,
        .text_hex      = 0xFFF7ED,
        .muted_hex     = 0xB89BA8,
    },
    [CHARM_THEME_EMERALD] = {
        .name          = "Emerald",
        .bg_hex        = 0x06100D,
        .surface_hex   = 0x11241E,
        .primary_hex   = 0x34D399,
        .secondary_hex = 0x2DD4BF,
        .eye_hex       = 0xD1FAE5,
        .text_hex      = 0xECFDF5,
        .muted_hex     = 0x86B0A0,
    },
    [CHARM_THEME_CYBER] = {
        .name          = "Cyber",
        .bg_hex        = 0x06050D,
        .surface_hex   = 0x18132B,
        .primary_hex   = 0xE879F9,
        .secondary_hex = 0x38BDF8,
        .eye_hex       = 0xF5D0FE,
        .text_hex      = 0xFAF5FF,
        .muted_hex     = 0xA78BFA,
    },
};

typedef struct {
    const char *heard;
    const char *reply;
} charm_dialogue_t;

static const charm_dialogue_t k_dialogues[] = {
    {
        "\"What's my afternoon like?\"",
        "Clear until 3 PM. Sunny 22C outside."
    },
    {
        "\"Save a note for my ESP32 build\"",
        "Saved: Order ESP32-S3 AMOLED board."
    },
    {
        "\"Set a 10 minute focus timer\"",
        "10m timer started. I'll buzz you!"
    },
    {
        "\"Any urgent messages?\"",
        "All quiet — just 1 ping from Alex."
    },
    {
        "\"Switch up my vibe\"",
        "Tap Style anytime to swap my look!"
    },
};

#define DIALOGUE_COUNT (sizeof(k_dialogues) / sizeof(k_dialogues[0]))

static const char *k_tap_quips[] = {
    "Hey! Ready when you are.",
    "Hold side button to talk!",
    "Double-click side button to lock.",
    "Try Fidget mode for a break!"
};

#define TAP_QUIP_COUNT (sizeof(k_tap_quips) / sizeof(k_tap_quips[0]))

static void emit_haptic(const charm_hal_t *hal, charm_haptic_pattern_t pat) {
    if (hal && hal->haptic_trigger) {
        hal->haptic_trigger(pat, hal->user_ctx);
    }
}

static void emit_log(const charm_hal_t *hal, const char *msg) {
    if (hal && hal->log_line) {
        hal->log_line("CHARM_FSM", msg, hal->user_ctx);
    }
}

const charm_theme_palette_t *charm_theme_get(charm_theme_id_t id) {
    if (id >= CHARM_THEME_COUNT) {
        id = CHARM_THEME_AURORA;
    }
    return &k_themes[id];
}

const char *charm_state_name(charm_state_t state) {
    switch (state) {
        case CHARM_STATE_LOCKED:    return "LOCKED";
        case CHARM_STATE_IDLE:      return "READY";
        case CHARM_STATE_LISTENING: return "LISTENING";
        case CHARM_STATE_THINKING:  return "THINKING";
        case CHARM_STATE_SPEAKING:  return "SPEAKING";
        case CHARM_STATE_FIDGET:    return "FIDGET";
        default:                    return "UNKNOWN";
    }
}

static void enter_state(charm_model_t *m, charm_state_t next, const charm_hal_t *hal) {
    if (m->state == next) {
        return;
    }
    m->prev_state = m->state;
    m->state = next;
    m->state_entered_ms = m->now_ms;

    switch (next) {
        case CHARM_STATE_LOCKED:
            charm_audio_stop_playback();
            charm_audio_play_chime(CHARM_CHIME_LOCK);
            m->unlock_progress = 0;
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            m->playing_echo = false;
            m->caption_title = "Muse Charm";
            m->caption_body  = "Hold side button or ring";
            emit_haptic(hal, CHARM_HAPTIC_TICK);
            emit_log(hal, "-> LOCKED");
            break;

        case CHARM_STATE_IDLE:
            charm_audio_stop_playback();
            if (m->prev_state == CHARM_STATE_LOCKED) {
                charm_audio_play_chime(CHARM_CHIME_UNLOCK);
            }
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            m->playing_echo = false;
            m->caption_title = "Muse";
            m->caption_body  = "Hold Talk or side button";
            emit_log(hal, "-> IDLE");
            break;

        case CHARM_STATE_LISTENING: {
            charm_audio_begin_listen(m->now_ms);
            charm_audio_status_t ast;
            charm_audio_get_status(&ast);
            m->playing_echo = false;
            m->caption_title = "Listening...";
            if (ast.mic_available && !ast.mic_muted) {
                m->caption_body = "Listening to live mic...";
            } else {
                m->caption_body = k_dialogues[m->reply_index % DIALOGUE_COUNT].heard;
            }
            emit_haptic(hal, CHARM_HAPTIC_LISTEN);
            emit_log(hal, "-> LISTENING");
            break;
        }

        case CHARM_STATE_THINKING: {
            charm_audio_end_listen();
            charm_audio_status_t ast;
            charm_audio_get_status(&ast);
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            m->caption_title = "Thinking...";
            if (ast.recorded_samples >= CHARM_AUDIO_FRAME_SAMPLES * 4U) {
                uint32_t tenths = (ast.recorded_samples * 10U) / CHARM_AUDIO_SAMPLE_RATE_HZ;
                snprintf(m->dynamic_caption, sizeof(m->dynamic_caption),
                         "Captured %lu.%lus voice PCM",
                         (unsigned long)(tenths / 10U), (unsigned long)(tenths % 10U));
                m->caption_body = m->dynamic_caption;
            } else {
                m->caption_body = k_dialogues[m->reply_index % DIALOGUE_COUNT].heard;
            }
            emit_haptic(hal, CHARM_HAPTIC_TICK);
            emit_log(hal, "-> THINKING");
            break;
        }

        case CHARM_STATE_SPEAKING:
            m->playing_echo = charm_audio_begin_playback();
            m->caption_title = "Muse";
            if (m->playing_echo) {
                charm_audio_status_t ast;
                charm_audio_get_status(&ast);
                uint32_t tenths = (ast.recorded_samples * 10U) / CHARM_AUDIO_SAMPLE_RATE_HZ;
                snprintf(m->dynamic_caption, sizeof(m->dynamic_caption),
                         "Playing %lu.%lus voice loopback",
                         (unsigned long)(tenths / 10U), (unsigned long)(tenths % 10U));
                m->caption_body = m->dynamic_caption;
            } else {
                m->caption_body = k_dialogues[m->reply_index % DIALOGUE_COUNT].reply;
                m->reply_index  = (uint8_t)((m->reply_index + 1) % DIALOGUE_COUNT);
            }
            emit_haptic(hal, CHARM_HAPTIC_TAP);
            emit_log(hal, "-> SPEAKING");
            break;

        case CHARM_STATE_FIDGET:
            charm_audio_stop_playback();
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            m->playing_echo = false;
            m->caption_title = "Orbit Pop";
            m->caption_body  = "Pop glowing orbs!";
            emit_haptic(hal, CHARM_HAPTIC_TAP);
            emit_log(hal, "-> FIDGET");
            break;
    }
}

void charm_model_init(charm_model_t *m, uint32_t now_ms) {
    if (!m) return;
    *m = (charm_model_t){0};
    m->state            = CHARM_STATE_LOCKED;
    m->prev_state       = CHARM_STATE_LOCKED;
    m->theme            = CHARM_THEME_AURORA;
    m->now_ms           = now_ms;
    m->state_entered_ms = now_ms;
    m->caption_title    = "Muse Charm";
    m->caption_body     = "Hold side button or ring";
    m->power.battery_pct    = 88;
    m->power.charging       = false;
    m->power.signal_bars    = 4;
    m->power.wifi_connected = true;
    m->power.ble_paired     = true;
}

bool charm_model_dispatch(charm_model_t *m, charm_event_t evt, const charm_hal_t *hal) {
    if (!m || evt == CHARM_EVT_NONE) return false;
    charm_state_t before = m->state;

    switch (evt) {
        case CHARM_EVT_UNLOCK:
            if (m->state == CHARM_STATE_LOCKED) {
                m->unlock_progress = 100;
                emit_haptic(hal, CHARM_HAPTIC_UNLOCK);
                enter_state(m, CHARM_STATE_IDLE, hal);
                m->happy_until_ms = m->now_ms + 900;
            }
            break;

        case CHARM_EVT_LOCK:
            if (m->state != CHARM_STATE_LOCKED) {
                enter_state(m, CHARM_STATE_LOCKED, hal);
            }
            break;

        case CHARM_EVT_PTT_START:
            if (m->state == CHARM_STATE_LOCKED) {
                emit_haptic(hal, CHARM_HAPTIC_ALERT);
            } else {
                enter_state(m, CHARM_STATE_LISTENING, hal);
            }
            break;

        case CHARM_EVT_PTT_END:
            if (m->state == CHARM_STATE_LISTENING) {
                enter_state(m, CHARM_STATE_THINKING, hal);
            }
            break;

        case CHARM_EVT_AVATAR_TAP:
            if (m->state == CHARM_STATE_IDLE) {
                static uint8_t s_quip = 0;
                m->happy_until_ms = m->now_ms + 950;
                m->caption_title  = "Muse";
                m->caption_body   = k_tap_quips[s_quip % TAP_QUIP_COUNT];
                s_quip = (uint8_t)((s_quip + 1) % TAP_QUIP_COUNT);
                emit_haptic(hal, CHARM_HAPTIC_TAP);
            } else if (m->state == CHARM_STATE_SPEAKING) {
                enter_state(m, CHARM_STATE_IDLE, hal);
                emit_haptic(hal, CHARM_HAPTIC_TICK);
            } else if (m->state == CHARM_STATE_LISTENING) {
                enter_state(m, CHARM_STATE_THINKING, hal);
            }
            break;

        case CHARM_EVT_CYCLE_THEME:
            m->theme = (charm_theme_id_t)((m->theme + 1) % CHARM_THEME_COUNT);
            m->happy_until_ms = m->now_ms + 700;
            if (m->state == CHARM_STATE_IDLE) {
                m->caption_title = charm_theme_get(m->theme)->name;
                m->caption_body  = "Avatar style updated";
            }
            emit_haptic(hal, CHARM_HAPTIC_TAP);
            break;

        case CHARM_EVT_OPEN_FIDGET:
            if (m->state != CHARM_STATE_LOCKED) {
                enter_state(m, CHARM_STATE_FIDGET, hal);
            }
            break;

        case CHARM_EVT_EXIT_FIDGET:
            if (m->state == CHARM_STATE_FIDGET) {
                enter_state(m, CHARM_STATE_IDLE, hal);
            }
            break;

        case CHARM_EVT_INTERRUPT:
            if (m->state == CHARM_STATE_LISTENING ||
                m->state == CHARM_STATE_THINKING ||
                m->state == CHARM_STATE_SPEAKING) {
                enter_state(m, CHARM_STATE_IDLE, hal);
            }
            break;

        default:
            break;
    }

    return (m->state != before);
}

void charm_model_update(charm_model_t *m, uint32_t now_ms, const charm_hal_t *hal) {
    if (!m) return;
    m->now_ms = now_ms;

    if (hal && hal->power_read) {
        hal->power_read(&m->power, hal->user_ctx);
    }

    uint32_t elapsed = now_ms - m->state_entered_ms;
    charm_audio_status_t ast;
    charm_audio_get_status(&ast);

    switch (m->state) {
        case CHARM_STATE_LISTENING: {
            if (ast.mic_available && !ast.mic_muted) {
                m->live_audio  = true;
                m->audio_level = ast.mic_rms;
                m->vad_active  = ast.vad_active;
                for (int i = 0; i < 5; i++) m->eq_bands[i] = ast.eq_bands[i];

                if (ast.vad_active) {
                    m->caption_body = "Voice detected...";
                } else if (ast.speech_detected_in_turn) {
                    m->caption_body = "Finishing turn...";
                } else {
                    m->caption_body = "Speak now (live mic)";
                }

                bool buf_full = (ast.recorded_samples >= (CHARM_AUDIO_SAMPLE_RATE_HZ * CHARM_LOOPBACK_MAX_SEC) - 320U);
                if (!m->btn_was_down) {
                    if (buf_full || charm_audio_vad_end_of_speech(now_ms, 1050U) || elapsed > 6000U) {
                        enter_state(m, CHARM_STATE_THINKING, hal);
                    }
                }
            } else {
                /* Fallback synthetic mic envelope when mic is muted or headless */
                m->live_audio = false;
                m->vad_active = false;
                uint32_t w1 = (now_ms / 45) % 24;
                uint32_t w2 = (now_ms / 83) % 16;
                int32_t  t1 = (w1 < 12) ? (int32_t)w1 : (int32_t)(24 - w1);
                int32_t  t2 = (w2 < 8)  ? (int32_t)w2 : (int32_t)(16 - w2);
                m->audio_level = (uint8_t)(24 + t1 * 4 + t2 * 3);
                if (m->audio_level > 100) m->audio_level = 100;

                if (!m->btn_was_down && elapsed > 3200U) {
                    enter_state(m, CHARM_STATE_THINKING, hal);
                }
            }
            break;
        }

        case CHARM_STATE_THINKING:
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            if (elapsed > (ast.recorded_samples >= CHARM_AUDIO_FRAME_SAMPLES * 4U ? 900U : 1700U)) {
                enter_state(m, CHARM_STATE_SPEAKING, hal);
            }
            break;

        case CHARM_STATE_SPEAKING: {
            if (m->playing_echo) {
                m->live_audio  = true;
                m->audio_level = ast.spk_rms;
                for (int i = 0; i < 5; i++) m->eq_bands[i] = ast.eq_bands[i];

                if (!ast.is_playing && elapsed > 350U) {
                    enter_state(m, CHARM_STATE_IDLE, hal);
                }
            } else {
                /* Speech cadence envelope with natural pauses between syllables */
                m->live_audio = false;
                uint32_t syllable = (now_ms / 95) % 10;
                uint32_t amp = (now_ms / 37) % 14;
                int32_t  tri = (amp < 7) ? (int32_t)amp : (int32_t)(14 - amp);
                if (syllable == 4 || syllable == 9) {
                    m->audio_level = 12;
                } else {
                    m->audio_level = (uint8_t)(30 + tri * 10);
                }
                if (elapsed > 4400U) {
                    enter_state(m, CHARM_STATE_IDLE, hal);
                }
            }
            break;
        }

        default:
            m->audio_level = 0;
            m->live_audio = false;
            m->vad_active = false;
            break;
    }
}

void charm_model_process_buttons(charm_model_t *m,
                                 const charm_button_state_t *btn,
                                 uint32_t now_ms,
                                 const charm_hal_t *hal) {
    if (!m || !btn) return;
    m->now_ms = now_ms;

    /* 1. Biometric Fingerprint / Hold-to-Unlock while LOCKED */
    bool unlock_input = btn->fingerprint_touched || btn->side_pressed;
    if (m->state == CHARM_STATE_LOCKED) {
        if (unlock_input) {
            if (!m->fp_was_down) {
                m->fp_down_ms = now_ms;
                m->fp_unlock_fired = false;
            }
            uint32_t held = now_ms - m->fp_down_ms;
            uint32_t pct = (held * 100) / 420;
            if (pct > 100) pct = 100;
            m->unlock_progress = (uint8_t)pct;

            if (held >= 420 && !m->fp_unlock_fired) {
                m->fp_unlock_fired = true;
                charm_model_dispatch(m, CHARM_EVT_UNLOCK, hal);
            }
        } else {
            if (m->unlock_progress > 0) {
                m->unlock_progress = (m->unlock_progress > 8) ? (uint8_t)(m->unlock_progress - 8) : 0;
            }
            m->fp_unlock_fired = false;
        }
        m->fp_was_down = unlock_input;
        m->btn_was_down = btn->side_pressed;
        return;
    }

    m->fp_was_down = unlock_input;

    /* 2. Side Power / Push-to-Talk Button while UNLOCKED */
    if (btn->side_pressed && !m->btn_was_down) {
        /* Rising edge */
        m->btn_down_ms = now_ms;
        m->btn_hold_fired = false;
    } else if (btn->side_pressed && m->btn_was_down) {
        /* Holding: start Push-To-Talk after 260ms */
        uint32_t held = now_ms - m->btn_down_ms;
        if (held >= 260 && !m->btn_hold_fired) {
            m->btn_hold_fired = true;
            charm_model_dispatch(m, CHARM_EVT_PTT_START, hal);
        }
    } else if (!btn->side_pressed && m->btn_was_down) {
        /* Falling edge */
        if (m->btn_hold_fired) {
            charm_model_dispatch(m, CHARM_EVT_PTT_END, hal);
        } else {
            /* Short press: check for double-click (<360ms) to lock */
            if (now_ms - m->btn_last_release_ms < 360) {
                charm_model_dispatch(m, CHARM_EVT_LOCK, hal);
                m->btn_last_release_ms = 0;
            } else {
                m->btn_last_release_ms = now_ms;
                if (m->state == CHARM_STATE_FIDGET) {
                    charm_model_dispatch(m, CHARM_EVT_EXIT_FIDGET, hal);
                } else if (m->state == CHARM_STATE_IDLE) {
                    /* Quick tap starts a voice turn demo */
                    charm_model_dispatch(m, CHARM_EVT_PTT_START, hal);
                } else if (m->state == CHARM_STATE_SPEAKING) {
                    charm_model_dispatch(m, CHARM_EVT_INTERRUPT, hal);
                }
            }
        }
    }

    m->btn_was_down = btn->side_pressed;
}
