#ifndef SHARPVOX_TEXT_COMMANDS_H
#define SHARPVOX_TEXT_COMMANDS_H

#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "KlattschParser.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TextCommands_CmdKind {
	TextCommands_kRate,
	TextCommands_kPitch,
	TextCommands_kVolume,
	TextCommands_kEffort,
	TextCommands_kVoice,
	TextCommands_kCustom,
	TextCommands_kTone,
	TextCommands_kLanguage
} TextCommands_CmdKind;

typedef struct TextCommands_Param {
	char* Name; // NUL-terminated stb_ds array
	float Value;
} TextCommands_Param;

typedef struct TextCommands_Command {
	TextCommands_CmdKind Type;
	int32_t		     Value;
	char*		     VoiceName; // NUL-terminated stb_ds array, NULL unless Voice
	TextCommands_Param*  Params;	// stb_ds array, for Custom
	uint32_t	     ToneArgs[2];
} TextCommands_Command;

typedef enum TextCommands_SegKind {
	TextCommands_kPlainText,
	TextCommands_kSinging,
	TextCommands_kCmd,
	TextCommands_kKlattschText
} TextCommands_SegKind;

// One parsed span, Kind says which of Text, Singing or Cmd is set
typedef struct TextCommands_Segment {
	TextCommands_SegKind Kind;
	char*		     Text; // stb_ds array, not NUL-terminated, for PlainText and KlattschText
	PhonemeToken*	     Singing;
	TextCommands_Command Cmd;
} TextCommands_Segment;

// Parse text into a list of Segments (stb_ds), handling [:rate N], [:pitch N],
// [:sing], [:talk], [:klattsch on/off], and [phoneme<dur,note> ...] singing blocks.
// If klattsch is given, [:klattsch on] resets its directive state to defaults.
TextCommands_Segment* TextCommands_ParseSegments(const char* text, size_t len, KlattschParserState* klattsch);
// Frees the segments and everything they own.
void TextCommands_FreeSegments(TextCommands_Segment* segments);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_TEXT_COMMANDS_H
