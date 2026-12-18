#ifndef MACOS_AUDIO_H
#define MACOS_AUDIO_H

#include "hal/charm_audio_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Populate a charm_audio_hal_t backed by native macOS AudioToolbox AudioQueues. */
void macos_audio_fill_hal(charm_audio_hal_t *out_hal);

/* Cleanly stop and dispose macOS input/output AudioQueues on app exit. */
void macos_audio_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* MACOS_AUDIO_H */
