#pragma once

// Per-player voices of skin packs. The pack's samples are loaded under their own prefix and swapped into the notes of
// the voice channels only, so the shared soundfonts and the resource cache are never modified.

#include <libultraship/libultra.h>
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

// Remembers the pack sample for "<prefix>/audio/samples/<name>_META"; other paths are ignored.
void VoicePack_Register(const char* archivePath);

// Game thread, on every voice sfx: notes which player's voice is at `pos`. The pitch is left as the caller set it.
void VoicePack_FilterSfx(Vec3f* pos);

// Audio thread, right after Audio_ProcessNotes.
void VoicePack_ApplyToNotes(void);

#ifdef __cplusplus
}
#endif
