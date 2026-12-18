#include "macos_audio.h"
#include <AudioToolbox/AudioToolbox.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define MIC_RING_CAP  32768U  /* Power of 2 (~2.0s @ 16 kHz) */
#define SPK_RING_CAP  65536U  /* Power of 2 (~4.0s @ 16 kHz) */
#define AQ_NUM_BUFS   4
#define AQ_FRAME_SMP  CHARM_AUDIO_FRAME_SAMPLES /* 320 samples = 20 ms */
#define AQ_FRAME_BYTE (AQ_FRAME_SMP * sizeof(int16_t))

typedef struct {
    int16_t      *data;
    uint32_t      cap;
    uint32_t      mask;
    atomic_uint   rd;
    atomic_uint   wr;
} pcm_ring_t;

static int16_t    s_mic_storage[MIC_RING_CAP];
static int16_t    s_spk_storage[SPK_RING_CAP];
static pcm_ring_t s_mic_ring = { s_mic_storage, MIC_RING_CAP, MIC_RING_CAP - 1U, 0, 0 };
static pcm_ring_t s_spk_ring = { s_spk_storage, SPK_RING_CAP, SPK_RING_CAP - 1U, 0, 0 };

static AudioQueueRef       s_in_queue  = NULL;
static AudioQueueRef       s_out_queue = NULL;
static AudioQueueBufferRef s_in_bufs[AQ_NUM_BUFS];
static AudioQueueBufferRef s_out_bufs[AQ_NUM_BUFS];
static atomic_bool         s_mic_running = false;
static atomic_bool         s_spk_running = false;

/* ============================================================================
 * Lock-Free Single-Producer / Single-Consumer PCM Ring Buffer
 * ========================================================================== */

static uint32_t ring_used(const pcm_ring_t *r) {
    uint32_t wr = atomic_load_explicit(&r->wr, memory_order_acquire);
    uint32_t rd = atomic_load_explicit(&r->rd, memory_order_acquire);
    return wr - rd;
}

static size_t ring_push(pcm_ring_t *r, const int16_t *src, size_t count) {
    uint32_t wr   = atomic_load_explicit(&r->wr, memory_order_relaxed);
    uint32_t rd   = atomic_load_explicit(&r->rd, memory_order_acquire);
    uint32_t free_space = r->cap - (wr - rd);
    if (count > free_space) {
        count = free_space;
    }
    for (size_t i = 0; i < count; i++) {
        r->data[(wr + (uint32_t)i) & r->mask] = src[i];
    }
    atomic_store_explicit(&r->wr, wr + (uint32_t)count, memory_order_release);
    return count;
}

static size_t ring_pop(pcm_ring_t *r, int16_t *dst, size_t max_count) {
    uint32_t rd    = atomic_load_explicit(&r->rd, memory_order_relaxed);
    uint32_t wr    = atomic_load_explicit(&r->wr, memory_order_acquire);
    uint32_t avail = wr - rd;
    if (max_count > avail) {
        max_count = avail;
    }
    for (size_t i = 0; i < max_count; i++) {
        dst[i] = r->data[(rd + (uint32_t)i) & r->mask];
    }
    atomic_store_explicit(&r->rd, rd + (uint32_t)max_count, memory_order_release);
    return max_count;
}

/* ============================================================================
 * AudioToolbox Callbacks (Real-Time Audio Threads)
 * ========================================================================== */

static void aq_input_cb(void *inUserData,
                        AudioQueueRef inAQ,
                        AudioQueueBufferRef inBuffer,
                        const AudioTimeStamp *inStartTime,
                        UInt32 inNumPackets,
                        const AudioStreamPacketDescription *inPacketDesc) {
    (void)inUserData;
    (void)inStartTime;
    (void)inNumPackets;
    (void)inPacketDesc;

    if (!atomic_load_explicit(&s_mic_running, memory_order_acquire)) {
        return;
    }

    size_t samples = inBuffer->mAudioDataByteSize / sizeof(int16_t);
    if (samples > 0) {
        ring_push(&s_mic_ring, (const int16_t *)inBuffer->mAudioData, samples);
    }

    AudioQueueEnqueueBuffer(inAQ, inBuffer, 0, NULL);
}

static void aq_output_cb(void *inUserData,
                         AudioQueueRef inAQ,
                         AudioQueueBufferRef inBuffer) {
    (void)inUserData;
    if (!atomic_load_explicit(&s_spk_running, memory_order_acquire)) {
        return;
    }

    int16_t *dst = (int16_t *)inBuffer->mAudioData;
    size_t popped = ring_pop(&s_spk_ring, dst, AQ_FRAME_SMP);
    if (popped < AQ_FRAME_SMP) {
        memset(&dst[popped], 0, (AQ_FRAME_SMP - popped) * sizeof(int16_t));
    }
    inBuffer->mAudioDataByteSize = AQ_FRAME_BYTE;
    AudioQueueEnqueueBuffer(inAQ, inBuffer, 0, NULL);
}

static AudioStreamBasicDescription make_pcm_asbd(uint32_t sample_rate_hz) {
    AudioStreamBasicDescription fmt = {0};
    fmt.mSampleRate       = (Float64)sample_rate_hz;
    fmt.mFormatID         = kAudioFormatLinearPCM;
    fmt.mFormatFlags      = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    fmt.mFramesPerPacket  = 1;
    fmt.mChannelsPerFrame = 1;
    fmt.mBitsPerChannel   = 16;
    fmt.mBytesPerFrame    = 2;
    fmt.mBytesPerPacket   = 2;
    return fmt;
}

/* ============================================================================
 * HAL Interface Implementations
 * ========================================================================== */

static bool macos_start_mic(uint32_t sample_rate_hz, void *user_ctx) {
    (void)user_ctx;
    if (atomic_load(&s_mic_running)) return true;

    atomic_store(&s_mic_ring.rd, 0);
    atomic_store(&s_mic_ring.wr, 0);

    AudioStreamBasicDescription fmt = make_pcm_asbd(sample_rate_hz);
    OSStatus st = AudioQueueNewInput(&fmt, aq_input_cb, NULL, NULL, kCFRunLoopCommonModes, 0, &s_in_queue);
    if (st != noErr || !s_in_queue) {
        fprintf(stderr, "[MACOS_AUD] AudioQueueNewInput failed (OSStatus=%d)\n", (int)st);
        return false;
    }

    for (int i = 0; i < AQ_NUM_BUFS; i++) {
        st = AudioQueueAllocateBuffer(s_in_queue, AQ_FRAME_BYTE, &s_in_bufs[i]);
        if (st != noErr) {
            AudioQueueDispose(s_in_queue, true);
            s_in_queue = NULL;
            return false;
        }
        AudioQueueEnqueueBuffer(s_in_queue, s_in_bufs[i], 0, NULL);
    }

    atomic_store_explicit(&s_mic_running, true, memory_order_release);
    st = AudioQueueStart(s_in_queue, NULL);
    if (st != noErr) {
        fprintf(stderr, "[MACOS_AUD] AudioQueueStart (mic) failed (OSStatus=%d) — check macOS mic permission\n", (int)st);
        atomic_store_explicit(&s_mic_running, false, memory_order_release);
        AudioQueueDispose(s_in_queue, true);
        s_in_queue = NULL;
        return false;
    }
    return true;
}

static void macos_stop_mic(void *user_ctx) {
    (void)user_ctx;
    if (!s_in_queue) return;
    atomic_store_explicit(&s_mic_running, false, memory_order_release);
    AudioQueueStop(s_in_queue, true);
    AudioQueueDispose(s_in_queue, true);
    s_in_queue = NULL;
}

static size_t macos_read_mic_pcm(int16_t *dst, size_t max_samples, void *user_ctx) {
    (void)user_ctx;
    if (!atomic_load_explicit(&s_mic_running, memory_order_acquire)) return 0;
    return ring_pop(&s_mic_ring, dst, max_samples);
}

static bool macos_start_speaker(uint32_t sample_rate_hz, void *user_ctx) {
    (void)user_ctx;
    if (atomic_load(&s_spk_running)) return true;

    atomic_store(&s_spk_ring.rd, 0);
    atomic_store(&s_spk_ring.wr, 0);

    AudioStreamBasicDescription fmt = make_pcm_asbd(sample_rate_hz);
    OSStatus st = AudioQueueNewOutput(&fmt, aq_output_cb, NULL, NULL, kCFRunLoopCommonModes, 0, &s_out_queue);
    if (st != noErr || !s_out_queue) {
        fprintf(stderr, "[MACOS_AUD] AudioQueueNewOutput failed (OSStatus=%d)\n", (int)st);
        return false;
    }

    atomic_store_explicit(&s_spk_running, true, memory_order_release);
    for (int i = 0; i < AQ_NUM_BUFS; i++) {
        st = AudioQueueAllocateBuffer(s_out_queue, AQ_FRAME_BYTE, &s_out_bufs[i]);
        if (st != noErr) {
            atomic_store_explicit(&s_spk_running, false, memory_order_release);
            AudioQueueDispose(s_out_queue, true);
            s_out_queue = NULL;
            return false;
        }
        memset(s_out_bufs[i]->mAudioData, 0, AQ_FRAME_BYTE);
        s_out_bufs[i]->mAudioDataByteSize = AQ_FRAME_BYTE;
        AudioQueueEnqueueBuffer(s_out_queue, s_out_bufs[i], 0, NULL);
    }

    st = AudioQueueStart(s_out_queue, NULL);
    if (st != noErr) {
        fprintf(stderr, "[MACOS_AUD] AudioQueueStart (speaker) failed (OSStatus=%d)\n", (int)st);
        atomic_store_explicit(&s_spk_running, false, memory_order_release);
        AudioQueueDispose(s_out_queue, true);
        s_out_queue = NULL;
        return false;
    }
    return true;
}

static void macos_stop_speaker(void *user_ctx) {
    (void)user_ctx;
    if (!s_out_queue) return;
    atomic_store_explicit(&s_spk_running, false, memory_order_release);
    AudioQueueStop(s_out_queue, true);
    AudioQueueDispose(s_out_queue, true);
    s_out_queue = NULL;
}

static size_t macos_write_speaker_pcm(const int16_t *src, size_t sample_count, void *user_ctx) {
    (void)user_ctx;
    if (!atomic_load_explicit(&s_spk_running, memory_order_acquire)) return 0;
    return ring_push(&s_spk_ring, src, sample_count);
}

static size_t macos_speaker_buffered(void *user_ctx) {
    (void)user_ctx;
    return (size_t)ring_used(&s_spk_ring);
}

static bool macos_is_mic_active(void *user_ctx) {
    (void)user_ctx;
    return atomic_load_explicit(&s_mic_running, memory_order_acquire);
}

void macos_audio_fill_hal(charm_audio_hal_t *out_hal) {
    if (!out_hal) return;
    out_hal->start_mic                = macos_start_mic;
    out_hal->stop_mic                 = macos_stop_mic;
    out_hal->read_mic_pcm             = macos_read_mic_pcm;
    out_hal->start_speaker            = macos_start_speaker;
    out_hal->stop_speaker             = macos_stop_speaker;
    out_hal->write_speaker_pcm        = macos_write_speaker_pcm;
    out_hal->speaker_buffered_samples = macos_speaker_buffered;
    out_hal->is_mic_active            = macos_is_mic_active;
}

void macos_audio_shutdown(void) {
    macos_stop_mic(NULL);
    macos_stop_speaker(NULL);
}
