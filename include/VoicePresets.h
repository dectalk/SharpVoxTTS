#ifndef SHARPVOX_VOICE_PRESETS_H
#define SHARPVOX_VOICE_PRESETS_H

#include "VoiceData.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Fills outVoice with the named preset (case-insensitive), returns false and prints a notice if unknown
bool VoicePresets_TryGet(const char* name, VoiceData* outVoice);
// Sets one voice parameter by name, clamped to a safe range, returns false if the name is unknown
bool VoicePresets_SetParam(VoiceData* v, const char* name, float value);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_VOICE_PRESETS_H
