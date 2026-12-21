#ifndef SHARPVOX_KLATTSCH_PARSER_H
#define SHARPVOX_KLATTSCH_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "VoiceData.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KlattschParser_TokenType {
	KlattschParser_kSyllableOpen,
	KlattschParser_kSyllableClose,
	KlattschParser_kPauseTok,
	KlattschParser_kStressMark,
	KlattschParser_kDirective,
	KlattschParser_kPhoneme,
	KlattschParser_kUnknown
} KlattschParser_TokenType;

// Directive targets, kKeyNone for a bracket key that names none of them
typedef enum KlattschParser_Key {
	KlattschParser_kKeyNone,
	KlattschParser_kBase,
	KlattschParser_kRate,
	KlattschParser_kPause,
	KlattschParser_kScale,
	KlattschParser_kVibrato,
	KlattschParser_kVibratoRate,
	KlattschParser_kTremolo,
	KlattschParser_kTremoloRate,
	KlattschParser_kAspiration,
	KlattschParser_kTilt,
	KlattschParser_kEffort
} KlattschParser_Key;

typedef struct KlattschParser_Token {
	KlattschParser_TokenType Type;
	KlattschParser_Key	 Key;
	int16_t			 Phon;
	float			 Ms;
	float			 Value;
	float			 PitchDelta;
	bool			 Relative;
	bool			 Reset;
	bool			 Stressed;
	bool			 Transient;
	bool			 Slurred;
} KlattschParser_Token;

// Directive values carried across Klattsch blocks
typedef struct KlattschParserState {
	float _curF0;
	float _curRate;
	float _curScale;
	float _curVibDepth;
	float _curVibRate;
	float _curTremDepth;
	float _curTremRate;
	float _curAsp;
	float _curTilt;
	float _curEffort;
} KlattschParserState;

void KlattschParser_Init(KlattschParserState* s);
void KlattschParser_Reset(KlattschParserState* s);
// Starts from the voice's pitch, rate, tract scale, vibrato and aspiration.
void KlattschParser_ResetVoice(KlattschParserState* s, const VoiceData* voice);
// Klattsch source to tokens (stb_ds, caller frees).
KlattschParser_Token* KlattschParser_Tokenize(const char* text, size_t len);
// Tokens to phoneme tokens (stb_ds, caller frees), updating the directive state.
PhonemeToken* KlattschParser_CompileToTokens(KlattschParserState* s, const KlattschParser_Token* tokens, size_t count);
// Klattsch code of a phoneme id, NULL for ids without one (silence included).
const char* KlattschParser_PhonemeName(int16_t phon);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_KLATTSCH_PARSER_H
