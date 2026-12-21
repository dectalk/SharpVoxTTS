#ifndef SHARPVOX_TTS_ENGINE_H
#define SHARPVOX_TTS_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "KlattschParser.h"
#include "Language.h"
#include "Phonemizer.h"
#include "SpeechRenderer.h"
#include "Synthesizer.h"
#include "VoiceData.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TtsEngine_kDefaultSampleRate 24000

typedef struct TtsEngine_PhonemeEvent {
	int16_t Phoneme;
	float	TimeSeconds;
	bool	IsWordStart;
	uint8_t Stress; // 0 none, 1 primary or emphatic, 2 secondary
} TtsEngine_PhonemeEvent;

// stores formant event data
typedef struct TtsEngine_FormantEvent {
	float TimeSeconds;
	float F1;
	float F2;
	float F3;
} TtsEngine_FormantEvent;

typedef struct TtsEngine_PitchFrameRecord {
	const char* Phoneme;
	int32_t	    FrameInPhon;
	int32_t	    F0;
	int32_t	    FujiExcursion; // smoothed phrase+accent+clause excursion
	int32_t	    PhraseResp;	   // Fujisaki phrase filter response
	int32_t	    AccentResp;	   // Fujisaki accent filter response
	int32_t	    BaselineOffset;
	int32_t	    TotalOffset;
} TtsEngine_PitchFrameRecord;

// Audio sinks return false to stop speaking
typedef bool (*TtsEngine_BufferFn)(const int16_t* buf, int32_t len, void* user);
typedef bool (*TtsEngine_ChunkFn)(const int16_t* buf, int32_t len,
				  const TtsEngine_PhonemeEvent* events, int32_t count,
				  const TtsEngine_FormantEvent* formants, int32_t formantCount,
				  void* user);

// Top-level TTS API. Converts text to audio via the full pipeline:
//   Phonemizer (text -> PhonemeToken[]) -> AudioProcessor (phoneme processing) ->
//   SpeechRenderer (formant targets) -> Synthesizer (PCM samples).
//
// Both speak paths stream clause by clause, so memory is bounded by the longest
// clause rather than the whole input. Each sentence or clause gets its own
// AudioProcessor.Process() call so pitch and duration resets happen at natural
// boundaries.
typedef struct TtsEngineState {
	int32_t		    SampleRate;
	VoiceData	    Voice;
	Language	    Lang;
	PhonemizerState	    Fe;
	KlattschParserState Klattsch;
	AudioProcessorState Be;
	SpeechRendererState Renderer;
	SynthesizerState    Synth;
} TtsEngineState;

void TtsEngine_Init(TtsEngineState* s, const VoiceData* voice, const uint8_t* dictData, size_t dictSize,
		    Phonemizer_SymbolFn symbols, int32_t sampleRate);
void TtsEngine_Free(TtsEngineState* s);
void TtsEngine_Copy(TtsEngineState* dst, const TtsEngineState* src);

void TtsEngine_SetVoice(TtsEngineState* s, const VoiceData* voice);
// Rebuilds the pipeline from Voice and SampleRate
void TtsEngine_ApplyVoice(TtsEngineState* s);

// Lowercase phoneme names of a word, each NUL terminated, an stb_ds array
char* TtsEngine_PhonemizeWord(TtsEngineState* s, const char* word, size_t length);

// Returns one record per synthesis frame (5 ms each) with pitch and Fujisaki diagnostics, an stb_ds array.
TtsEngine_PitchFrameRecord* TtsEngine_DumpPitchFrames(TtsEngineState* s, const char* text, size_t length);

// Both return false when a sink stopped them
bool TtsEngine_Speak(TtsEngineState* s, const char* text, size_t length, TtsEngine_BufferFn onBuffer, void* user);
// Streams audio chunks together with the phoneme events whose onsets fall
// inside each chunk (often 0 or 1), and the 60hz formant events
bool TtsEngine_SpeakWithEvents(TtsEngineState* s, const char* text, size_t length, TtsEngine_ChunkFn onChunk, void* user);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_TTS_ENGINE_H
