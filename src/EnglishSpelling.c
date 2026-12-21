#include "../include/EnglishSpelling.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"

#include <string.h>

// Hardcoded letter pronunciations - A-Z indexed by (char - 'A').
// Stress opcode placed immediately before the stressed vowel.
// Never routed through dict or LTS so missing entries can't break them.
static const uint8_t EnglishSpelling_kLetterA[] = {0x38, 0x0C};						  // A  -> EY
static const uint8_t EnglishSpelling_kLetterB[] = {0x2D, 0x38, 0x00};					  // B  -> B IY
static const uint8_t EnglishSpelling_kLetterC[] = {0x27, 0x38, 0x00};					  // C  -> S IY
static const uint8_t EnglishSpelling_kLetterD[] = {0x2F, 0x38, 0x00};					  // D  -> D IY
static const uint8_t EnglishSpelling_kLetterE[] = {0x38, 0x00};						  // E  -> IY
static const uint8_t EnglishSpelling_kLetterF[] = {0x38, 0x02, 0x23};					  // F  -> EH F
static const uint8_t EnglishSpelling_kLetterG[] = {0x33, 0x38, 0x00};					  // G  -> JH IY
static const uint8_t EnglishSpelling_kLetterH[] = {0x38, 0x0C, 0x32};					  // H  -> EY CH  (aitch)
static const uint8_t EnglishSpelling_kLetterI[] = {0x38, 0x0D};						  // I  -> AY
static const uint8_t EnglishSpelling_kLetterJ[] = {0x33, 0x38, 0x0C};					  // J  -> JH EY
static const uint8_t EnglishSpelling_kLetterK[] = {0x30, 0x38, 0x0C};					  // K  -> K EY
static const uint8_t EnglishSpelling_kLetterL[] = {0x38, 0x02, 0x1E};					  // L  -> EH L
static const uint8_t EnglishSpelling_kLetterM[] = {0x38, 0x02, 0x18};					  // M  -> EH M
static const uint8_t EnglishSpelling_kLetterN[] = {0x38, 0x02, 0x19};					  // N  -> EH N
static const uint8_t EnglishSpelling_kLetterO[] = {0x38, 0x10};						  // O  -> OW
static const uint8_t EnglishSpelling_kLetterP[] = {0x2C, 0x38, 0x00};					  // P  -> P IY
static const uint8_t EnglishSpelling_kLetterQ[] = {0x30, 0x1C, 0x38, 0x0B};				  // Q  -> K Y UW  (cue)
static const uint8_t EnglishSpelling_kLetterR[] = {0x38, 0x08, 0x1D};					  // R  -> AA R
static const uint8_t EnglishSpelling_kLetterS[] = {0x38, 0x02, 0x27};					  // S  -> EH S
static const uint8_t EnglishSpelling_kLetterT[] = {0x2E, 0x38, 0x00};					  // T  -> T IY
static const uint8_t EnglishSpelling_kLetterU[] = {0x1C, 0x38, 0x0B};					  // U  -> Y UW
static const uint8_t EnglishSpelling_kLetterV[] = {0x24, 0x38, 0x00};					  // V  -> V IY
static const uint8_t EnglishSpelling_kLetterW[] = {0x2F, 0x38, 0x07, 0x2D, 0x05, 0x1E, 0x1C, 0x38, 0x0B}; // W  -> D AH B AX L Y UW  (double-you)
static const uint8_t EnglishSpelling_kLetterX[] = {0x38, 0x02, 0x30, 0x27};				  // X  -> EH K S
static const uint8_t EnglishSpelling_kLetterY[] = {0x1B, 0x38, 0x0D};					  // Y  -> W AY
static const uint8_t EnglishSpelling_kLetterZ[] = {0x28, 0x38, 0x00};					  // Z  -> Z IY

typedef struct EnglishSpelling_Entry {
	const char*    key;
	const uint8_t* data;
	size_t	       len;
} EnglishSpelling_Entry;

static const EnglishSpelling_Entry EnglishSpelling_kLetters[26] = {
    {NULL, EnglishSpelling_kLetterA, sizeof(EnglishSpelling_kLetterA)},
    {NULL, EnglishSpelling_kLetterB, sizeof(EnglishSpelling_kLetterB)},
    {NULL, EnglishSpelling_kLetterC, sizeof(EnglishSpelling_kLetterC)},
    {NULL, EnglishSpelling_kLetterD, sizeof(EnglishSpelling_kLetterD)},
    {NULL, EnglishSpelling_kLetterE, sizeof(EnglishSpelling_kLetterE)},
    {NULL, EnglishSpelling_kLetterF, sizeof(EnglishSpelling_kLetterF)},
    {NULL, EnglishSpelling_kLetterG, sizeof(EnglishSpelling_kLetterG)},
    {NULL, EnglishSpelling_kLetterH, sizeof(EnglishSpelling_kLetterH)},
    {NULL, EnglishSpelling_kLetterI, sizeof(EnglishSpelling_kLetterI)},
    {NULL, EnglishSpelling_kLetterJ, sizeof(EnglishSpelling_kLetterJ)},
    {NULL, EnglishSpelling_kLetterK, sizeof(EnglishSpelling_kLetterK)},
    {NULL, EnglishSpelling_kLetterL, sizeof(EnglishSpelling_kLetterL)},
    {NULL, EnglishSpelling_kLetterM, sizeof(EnglishSpelling_kLetterM)},
    {NULL, EnglishSpelling_kLetterN, sizeof(EnglishSpelling_kLetterN)},
    {NULL, EnglishSpelling_kLetterO, sizeof(EnglishSpelling_kLetterO)},
    {NULL, EnglishSpelling_kLetterP, sizeof(EnglishSpelling_kLetterP)},
    {NULL, EnglishSpelling_kLetterQ, sizeof(EnglishSpelling_kLetterQ)},
    {NULL, EnglishSpelling_kLetterR, sizeof(EnglishSpelling_kLetterR)},
    {NULL, EnglishSpelling_kLetterS, sizeof(EnglishSpelling_kLetterS)},
    {NULL, EnglishSpelling_kLetterT, sizeof(EnglishSpelling_kLetterT)},
    {NULL, EnglishSpelling_kLetterU, sizeof(EnglishSpelling_kLetterU)},
    {NULL, EnglishSpelling_kLetterV, sizeof(EnglishSpelling_kLetterV)},
    {NULL, EnglishSpelling_kLetterW, sizeof(EnglishSpelling_kLetterW)},
    {NULL, EnglishSpelling_kLetterX, sizeof(EnglishSpelling_kLetterX)},
    {NULL, EnglishSpelling_kLetterY, sizeof(EnglishSpelling_kLetterY)},
    {NULL, EnglishSpelling_kLetterZ, sizeof(EnglishSpelling_kLetterZ)},
};

// Phoneme sequences for every word the normalizer can produce.
// Checked before dict + LTS so dictionary swaps never affect normalizer output.

static const uint8_t EnglishSpelling_kWord_ZERO[]  = {0x28, 0x38, 0x01, 0x1D, 0x10};
static const uint8_t EnglishSpelling_kWord_ONE[]   = {0x1B, 0x38, 0x07, 0x19};
static const uint8_t EnglishSpelling_kWord_TWO[]   = {0x2E, 0x38, 0x0B};
static const uint8_t EnglishSpelling_kWord_THREE[] = {0x25, 0x1D, 0x38, 0x00};
static const uint8_t EnglishSpelling_kWord_FOUR[]  = {0x23, 0x38, 0x09, 0x1D};
static const uint8_t EnglishSpelling_kWord_FIVE[]  = {0x23, 0x38, 0x0D, 0x24};
static const uint8_t EnglishSpelling_kWord_SIX[]   = {0x27, 0x38, 0x01, 0x30, 0x27};
static const uint8_t EnglishSpelling_kWord_SEVEN[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_EIGHT[] = {0x38, 0x0C, 0x2E};
static const uint8_t EnglishSpelling_kWord_NINE[]  = {0x19, 0x38, 0x0D, 0x19};
//    Teens
static const uint8_t EnglishSpelling_kWord_TEN[]       = {0x2E, 0x38, 0x02, 0x19};
static const uint8_t EnglishSpelling_kWord_ELEVEN[]    = {0x04, 0x1E, 0x38, 0x02, 0x24, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_TWELVE[]    = {0x2E, 0x1B, 0x38, 0x02, 0x1E, 0x24};
static const uint8_t EnglishSpelling_kWord_THIRTEEN[]  = {0x25, 0x38, 0x06, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_FOURTEEN[]  = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_FIFTEEN[]   = {0x23, 0x04, 0x23, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_SIXTEEN[]   = {0x27, 0x04, 0x30, 0x27, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_SEVENTEEN[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_EIGHTEEN[]  = {0x0C, 0x2E, 0x38, 0x00, 0x19};
static const uint8_t EnglishSpelling_kWord_NINETEEN[]  = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x38, 0x00, 0x19};
//    Tens
static const uint8_t EnglishSpelling_kWord_TWENTY[]  = {0x2E, 0x1B, 0x38, 0x02, 0x19, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_THIRTY[]  = {0x25, 0x38, 0x06, 0x2F, 0x39, 0x00};
static const uint8_t EnglishSpelling_kWord_FORTY[]   = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_FIFTY[]   = {0x23, 0x38, 0x01, 0x23, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_SIXTY[]   = {0x27, 0x38, 0x01, 0x30, 0x27, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_SEVENTY[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_EIGHTY[]  = {0x38, 0x0C, 0x2E, 0x00};
static const uint8_t EnglishSpelling_kWord_NINETY[]  = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x00};
//    Large / misc number
static const uint8_t EnglishSpelling_kWord_HUNDRED[]  = {0x2B, 0x38, 0x07, 0x19, 0x2F, 0x1D, 0x05, 0x2F};
static const uint8_t EnglishSpelling_kWord_THOUSAND[] = {0x25, 0x38, 0x0F, 0x28, 0x05, 0x19, 0x2F};
static const uint8_t EnglishSpelling_kWord_MILLION[]  = {0x18, 0x38, 0x01, 0x1E, 0x1C, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_BILLION[]  = {0x2D, 0x38, 0x01, 0x1E, 0x1C, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_OH[]	      = {0x38, 0x10};
static const uint8_t EnglishSpelling_kWord_POINT[]    = {0x2C, 0x38, 0x0E, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_AND[]      = {0x05, 0x19, 0x2F};
//    Currency / percent
static const uint8_t EnglishSpelling_kWord_DOLLAR[]  = {0x2F, 0x38, 0x08, 0x1E, 0x06};
static const uint8_t EnglishSpelling_kWord_DOLLARS[] = {0x2F, 0x38, 0x08, 0x1E, 0x06, 0x28};
static const uint8_t EnglishSpelling_kWord_CENT[]    = {0x27, 0x38, 0x02, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_CENTS[]   = {0x27, 0x38, 0x02, 0x19, 0x2E, 0x27};
static const uint8_t EnglishSpelling_kWord_PERCENT[] = {0x2C, 0x06, 0x27, 0x38, 0x02, 0x19, 0x2E};
//    Ordinals
static const uint8_t EnglishSpelling_kWord_ZEROTH[]	 = {0x28, 0x38, 0x00, 0x1D, 0x10, 0x25};
static const uint8_t EnglishSpelling_kWord_FIRST[]	 = {0x23, 0x38, 0x06, 0x27, 0x2E};
static const uint8_t EnglishSpelling_kWord_SECOND[]	 = {0x27, 0x38, 0x02, 0x30, 0x05, 0x19, 0x2F};
static const uint8_t EnglishSpelling_kWord_THIRD[]	 = {0x25, 0x38, 0x06, 0x2F};
static const uint8_t EnglishSpelling_kWord_FOURTH[]	 = {0x23, 0x38, 0x09, 0x1D, 0x25};
static const uint8_t EnglishSpelling_kWord_FIFTH[]	 = {0x23, 0x38, 0x01, 0x23, 0x25};
static const uint8_t EnglishSpelling_kWord_SIXTH[]	 = {0x27, 0x38, 0x01, 0x30, 0x27, 0x25};
static const uint8_t EnglishSpelling_kWord_SEVENTH[]	 = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_EIGHTH[]	 = {0x38, 0x0C, 0x2E, 0x25};
static const uint8_t EnglishSpelling_kWord_NINTH[]	 = {0x19, 0x38, 0x0D, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_TENTH[]	 = {0x2E, 0x38, 0x02, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_ELEVENTH[]	 = {0x04, 0x1E, 0x38, 0x02, 0x24, 0x05, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_TWELFTH[]	 = {0x2E, 0x1B, 0x38, 0x02, 0x1E, 0x23, 0x25};
static const uint8_t EnglishSpelling_kWord_THIRTEENTH[]	 = {0x25, 0x38, 0x06, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_FOURTEENTH[]	 = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_FIFTEENTH[]	 = {0x23, 0x04, 0x23, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_SIXTEENTH[]	 = {0x27, 0x04, 0x30, 0x27, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_SEVENTEENTH[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_EIGHTEENTH[]	 = {0x0C, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_NINETEENTH[]	 = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x38, 0x00, 0x19, 0x25};
static const uint8_t EnglishSpelling_kWord_TWENTIETH[]	 = {0x2E, 0x1B, 0x38, 0x02, 0x19, 0x2E, 0x00, 0x05, 0x25};
static const uint8_t EnglishSpelling_kWord_THIRTIETH[]	 = {0x25, 0x38, 0x06, 0x2E, 0x00, 0x05, 0x25};
static const uint8_t EnglishSpelling_kWord_FORTIETH[]	 = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x00, 0x04, 0x25};
static const uint8_t EnglishSpelling_kWord_FIFTIETH[]	 = {0x23, 0x38, 0x01, 0x23, 0x2E, 0x00, 0x04, 0x25};
static const uint8_t EnglishSpelling_kWord_SIXTIETH[]	 = {0x27, 0x38, 0x01, 0x30, 0x27, 0x2E, 0x00, 0x04, 0x25};
static const uint8_t EnglishSpelling_kWord_SEVENTIETH[]	 = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x00, 0x04, 0x25};
static const uint8_t EnglishSpelling_kWord_EIGHTIETH[]	 = {0x38, 0x0C, 0x2E, 0x00, 0x04, 0x25};
static const uint8_t EnglishSpelling_kWord_NINETIETH[]	 = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x00, 0x04, 0x25};
//    Letter names (used by dotted abbreviation expansions)
static const uint8_t EnglishSpelling_kWord_AY[]	 = {0x38, 0x0C};
static const uint8_t EnglishSpelling_kWord_BEE[] = {0x2D, 0x38, 0x00};
static const uint8_t EnglishSpelling_kWord_SEE[] = {0x27, 0x38, 0x00};
static const uint8_t EnglishSpelling_kWord_DEE[] = {0x2F, 0x38, 0x00};
static const uint8_t EnglishSpelling_kWord_EF[]	 = {0x38, 0x02, 0x23};
static const uint8_t EnglishSpelling_kWord_EM[]	 = {0x38, 0x02, 0x18};
static const uint8_t EnglishSpelling_kWord_PEE[] = {0x2C, 0x38, 0x00};
//    Dotted abbreviation expansions
static const uint8_t EnglishSpelling_kWord_THAT[]	= {0x26, 0x38, 0x03, 0x2E};
static const uint8_t EnglishSpelling_kWord_IS[]		= {0x38, 0x01, 0x28};
static const uint8_t EnglishSpelling_kWord_FOR[]	= {0x23, 0x38, 0x09, 0x1D};
static const uint8_t EnglishSpelling_kWord_EXAMPLE[]	= {0x04, 0x31, 0x28, 0x38, 0x03, 0x18, 0x2C, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_POSTSCRIPT[] = {0x2C, 0x38, 0x10, 0x27, 0x30, 0x1D, 0x39, 0x01, 0x2C, 0x2E};
static const uint8_t EnglishSpelling_kWord_WITH[]	= {0x1B, 0x38, 0x01, 0x26};
static const uint8_t EnglishSpelling_kWord_REGARD[]	= {0x1D, 0x04, 0x31, 0x38, 0x08, 0x1D, 0x2F};
static const uint8_t EnglishSpelling_kWord_TO[]		= {0x2E, 0x38, 0x0B};
//    Titles
static const uint8_t EnglishSpelling_kWord_DOCTOR[]    = {0x2F, 0x38, 0x08, 0x30, 0x2E, 0x06};
static const uint8_t EnglishSpelling_kWord_MISTER[]    = {0x18, 0x38, 0x01, 0x27, 0x2E, 0x06};
static const uint8_t EnglishSpelling_kWord_MISSUS[]    = {0x18, 0x38, 0x01, 0x27, 0x04, 0x28};
static const uint8_t EnglishSpelling_kWord_MISS[]      = {0x18, 0x38, 0x01, 0x27};
static const uint8_t EnglishSpelling_kWord_PROFESSOR[] = {0x2C, 0x1D, 0x05, 0x23, 0x38, 0x02, 0x27, 0x06};
static const uint8_t EnglishSpelling_kWord_JUNIOR[]    = {0x33, 0x38, 0x0B, 0x19, 0x1C, 0x06};
static const uint8_t EnglishSpelling_kWord_SENIOR[]    = {0x27, 0x38, 0x00, 0x19, 0x1C, 0x06};
//    Common abbreviation expansions
static const uint8_t EnglishSpelling_kWord_VERSUS[]	   = {0x24, 0x38, 0x06, 0x27, 0x05, 0x27};
static const uint8_t EnglishSpelling_kWord_ETCETERA[]	   = {0x38, 0x02, 0x2E, 0x27, 0x38, 0x02, 0x2E, 0x06, 0x05};
static const uint8_t EnglishSpelling_kWord_APPROXIMATELY[] = {0x05, 0x2C, 0x1D, 0x38, 0x08, 0x30, 0x27, 0x05, 0x18, 0x05, 0x2E, 0x1E, 0x00};
static const uint8_t EnglishSpelling_kWord_MAXIMUM[]	   = {0x18, 0x38, 0x03, 0x30, 0x27, 0x05, 0x18, 0x05, 0x18};
static const uint8_t EnglishSpelling_kWord_MINIMUM[]	   = {0x18, 0x38, 0x01, 0x19, 0x05, 0x18, 0x05, 0x18};
static const uint8_t EnglishSpelling_kWord_AVERAGE[]	   = {0x38, 0x03, 0x24, 0x06, 0x04, 0x33};
static const uint8_t EnglishSpelling_kWord_VOLUME[]	   = {0x24, 0x38, 0x08, 0x1E, 0x1C, 0x0B, 0x18};
static const uint8_t EnglishSpelling_kWord_FIGURE[]	   = {0x23, 0x38, 0x01, 0x31, 0x1C, 0x06};
static const uint8_t EnglishSpelling_kWord_REFERENCE[]	   = {0x1D, 0x38, 0x02, 0x23, 0x06, 0x05, 0x19, 0x27};
static const uint8_t EnglishSpelling_kWord_ESTABLISHED[]   = {0x04, 0x27, 0x2E, 0x38, 0x03, 0x2D, 0x1E, 0x04, 0x29, 0x2E};
static const uint8_t EnglishSpelling_kWord_CONTINUED[]	   = {0x30, 0x05, 0x19, 0x2E, 0x38, 0x01, 0x19, 0x1C, 0x0B, 0x2F};
static const uint8_t EnglishSpelling_kWord_ABBREVIATION[]  = {0x05, 0x2D, 0x1D, 0x39, 0x00, 0x24, 0x00, 0x38, 0x0C, 0x29, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_ATTRIBUTED[]	   = {0x05, 0x2E, 0x1D, 0x38, 0x01, 0x2D, 0x1C, 0x05, 0x2E, 0x04, 0x2F};
static const uint8_t EnglishSpelling_kWord_DISTRICT[]	   = {0x2F, 0x38, 0x01, 0x27, 0x2E, 0x1D, 0x04, 0x30, 0x2E};
static const uint8_t EnglishSpelling_kWord_POPULATION[]	   = {0x2C, 0x39, 0x08, 0x2C, 0x1C, 0x05, 0x1E, 0x38, 0x0C, 0x29, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_TEMPERATURE[]   = {0x2E, 0x38, 0x02, 0x18, 0x2C, 0x1D, 0x05, 0x32, 0x06};
static const uint8_t EnglishSpelling_kWord_TECHNICAL[]	   = {0x2E, 0x38, 0x02, 0x30, 0x19, 0x04, 0x30, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_ELECTRIC[]	   = {0x04, 0x1E, 0x38, 0x02, 0x30, 0x2E, 0x1D, 0x04, 0x30};
//    Address
static const uint8_t EnglishSpelling_kWord_STREET[]    = {0x27, 0x2E, 0x1D, 0x38, 0x00, 0x2E};
static const uint8_t EnglishSpelling_kWord_AVENUE[]    = {0x38, 0x03, 0x24, 0x05, 0x19, 0x39, 0x0B};
static const uint8_t EnglishSpelling_kWord_BOULEVARD[] = {0x2D, 0x38, 0x0A, 0x1E, 0x05, 0x24, 0x39, 0x08, 0x1D, 0x2F};
static const uint8_t EnglishSpelling_kWord_ROAD[]      = {0x1D, 0x38, 0x10, 0x2F};
static const uint8_t EnglishSpelling_kWord_LANE[]      = {0x1E, 0x38, 0x0C, 0x19};
//    Military
static const uint8_t EnglishSpelling_kWord_LIEUTENANT[] = {0x1E, 0x0B, 0x2E, 0x38, 0x02, 0x19, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_CAPTAIN[]	= {0x30, 0x38, 0x03, 0x2C, 0x2E, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_GENERAL[]	= {0x33, 0x38, 0x02, 0x19, 0x06, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_SERGEANT[]	= {0x27, 0x38, 0x08, 0x1D, 0x33, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_PRIVATE[]	= {0x2C, 0x1D, 0x38, 0x0D, 0x24, 0x05, 0x2E};
static const uint8_t EnglishSpelling_kWord_COLONEL[]	= {0x30, 0x38, 0x06, 0x19, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_MAJOR[]	= {0x18, 0x38, 0x0C, 0x33, 0x06};
static const uint8_t EnglishSpelling_kWord_REVEREND[]	= {0x1D, 0x38, 0x02, 0x24, 0x06, 0x05, 0x19, 0x2F};
//    Org
static const uint8_t EnglishSpelling_kWord_DEPARTMENT[]	    = {0x2F, 0x04, 0x2C, 0x38, 0x08, 0x1D, 0x2E, 0x18, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_INCORPORATED[]   = {0x39, 0x01, 0x19, 0x30, 0x38, 0x09, 0x1D, 0x2C, 0x06, 0x39, 0x0C, 0x2E, 0x04, 0x2F};
static const uint8_t EnglishSpelling_kWord_CORPORATION[]    = {0x30, 0x39, 0x09, 0x1D, 0x2C, 0x06, 0x38, 0x0C, 0x29, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_GOVERNMENT[]	    = {0x31, 0x38, 0x07, 0x24, 0x06, 0x18, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_DIVISION[]	    = {0x2F, 0x04, 0x24, 0x38, 0x01, 0x2A, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_INTERNATIONAL[]  = {0x39, 0x01, 0x19, 0x2E, 0x06, 0x19, 0x38, 0x03, 0x29, 0x05, 0x19, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_NATIONAL[]	    = {0x19, 0x38, 0x03, 0x29, 0x05, 0x19, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_ASSOCIATION[]    = {0x05, 0x27, 0x39, 0x10, 0x27, 0x00, 0x38, 0x0C, 0x29, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_ADMINISTRATION[] = {0x03, 0x2F, 0x18, 0x39, 0x01, 0x19, 0x04, 0x27, 0x2E, 0x1D, 0x38, 0x0C, 0x29, 0x05, 0x19};
static const uint8_t EnglishSpelling_kWord_ASSISTANT[]	    = {0x05, 0x27, 0x38, 0x01, 0x27, 0x2E, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_MANAGER[]	    = {0x18, 0x38, 0x03, 0x19, 0x05, 0x33, 0x06};
static const uint8_t EnglishSpelling_kWord_DIRECTOR[]	    = {0x2F, 0x06, 0x38, 0x02, 0x30, 0x2E, 0x06};
//    Months
static const uint8_t EnglishSpelling_kWord_JANUARY[]   = {0x33, 0x38, 0x03, 0x19, 0x1C, 0x0B, 0x39, 0x02, 0x1D, 0x00};
static const uint8_t EnglishSpelling_kWord_FEBRUARY[]  = {0x23, 0x38, 0x02, 0x2D, 0x1C, 0x05, 0x1B, 0x39, 0x02, 0x1D, 0x00};
static const uint8_t EnglishSpelling_kWord_MARCH[]     = {0x18, 0x38, 0x08, 0x1D, 0x32};
static const uint8_t EnglishSpelling_kWord_APRIL[]     = {0x38, 0x0C, 0x2C, 0x1D, 0x05, 0x1E};
static const uint8_t EnglishSpelling_kWord_JUNE[]      = {0x33, 0x38, 0x0B, 0x19};
static const uint8_t EnglishSpelling_kWord_JULY[]      = {0x33, 0x39, 0x0B, 0x1E, 0x38, 0x0D};
static const uint8_t EnglishSpelling_kWord_AUGUST[]    = {0x38, 0x08, 0x31, 0x05, 0x27, 0x2E};
static const uint8_t EnglishSpelling_kWord_SEPTEMBER[] = {0x27, 0x02, 0x2C, 0x2E, 0x38, 0x02, 0x18, 0x2D, 0x06};
static const uint8_t EnglishSpelling_kWord_OCTOBER[]   = {0x08, 0x30, 0x2E, 0x38, 0x10, 0x2D, 0x06};
static const uint8_t EnglishSpelling_kWord_NOVEMBER[]  = {0x19, 0x10, 0x24, 0x38, 0x02, 0x18, 0x2D, 0x06};
static const uint8_t EnglishSpelling_kWord_DECEMBER[]  = {0x2F, 0x04, 0x27, 0x38, 0x02, 0x18, 0x2D, 0x06};
//    I-contractions (stripped "ILL"/"ID" are real words with wrong vowel)
static const uint8_t EnglishSpelling_kWord_I_M[]  = {0x38, 0x0D, 0x18};
static const uint8_t EnglishSpelling_kWord_I_LL[] = {0x38, 0x0D, 0x1E};
static const uint8_t EnglishSpelling_kWord_I_VE[] = {0x38, 0x0D, 0x24};
static const uint8_t EnglishSpelling_kWord_I_D[]  = {0x38, 0x0D, 0x2F};
//    YOU-contractions
static const uint8_t EnglishSpelling_kWord_YOU_RE[] = {0x1C, 0x38, 0x0A, 0x1D};
static const uint8_t EnglishSpelling_kWord_YOU_LL[] = {0x1C, 0x38, 0x0B, 0x1E};
static const uint8_t EnglishSpelling_kWord_YOU_VE[] = {0x1C, 0x38, 0x0B, 0x24};
static const uint8_t EnglishSpelling_kWord_YOU_D[]  = {0x1C, 0x38, 0x0B, 0x2F};
//    HE/SHE-contractions (stripped "HED"/"HELL"/"SHED"/"SHELL" are real words)
static const uint8_t EnglishSpelling_kWord_HE_S[]   = {0x2B, 0x38, 0x00, 0x28};
static const uint8_t EnglishSpelling_kWord_HE_D[]   = {0x2B, 0x38, 0x00, 0x2F};
static const uint8_t EnglishSpelling_kWord_HE_LL[]  = {0x2B, 0x38, 0x00, 0x1E};
static const uint8_t EnglishSpelling_kWord_SHE_S[]  = {0x29, 0x38, 0x00, 0x28};
static const uint8_t EnglishSpelling_kWord_SHE_D[]  = {0x29, 0x38, 0x00, 0x2F};
static const uint8_t EnglishSpelling_kWord_SHE_LL[] = {0x29, 0x38, 0x00, 0x1E};
//    WE-contractions (stripped "WERE"/"WED"/"WELL" are real words with wrong vowel)
static const uint8_t EnglishSpelling_kWord_WE_RE[] = {0x1B, 0x38, 0x00, 0x1D};
static const uint8_t EnglishSpelling_kWord_WE_VE[] = {0x1B, 0x38, 0x00, 0x24};
static const uint8_t EnglishSpelling_kWord_WE_D[]  = {0x1B, 0x38, 0x00, 0x2F};
static const uint8_t EnglishSpelling_kWord_WE_LL[] = {0x1B, 0x38, 0x00, 0x1E};
//    THEY-contractions
static const uint8_t EnglishSpelling_kWord_THEY_RE[] = {0x26, 0x38, 0x0C, 0x1D};
static const uint8_t EnglishSpelling_kWord_THEY_VE[] = {0x26, 0x38, 0x0C, 0x24};
static const uint8_t EnglishSpelling_kWord_THEY_D[]  = {0x26, 0x38, 0x0C, 0x2F};
static const uint8_t EnglishSpelling_kWord_THEY_LL[] = {0x26, 0x38, 0x0C, 0x1E};
//    Negation contractions
static const uint8_t EnglishSpelling_kWord_ISN_T[]     = {0x38, 0x01, 0x28, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_AREN_T[]    = {0x38, 0x08, 0x1D, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_WASN_T[]    = {0x1B, 0x38, 0x07, 0x28, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_WEREN_T[]   = {0x1B, 0x38, 0x06, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_HASN_T[]    = {0x2B, 0x38, 0x03, 0x28, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_HAVEN_T[]   = {0x2B, 0x38, 0x03, 0x24, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_HADN_T[]    = {0x2B, 0x38, 0x03, 0x2F, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_DOESN_T[]   = {0x2F, 0x38, 0x07, 0x28, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_DIDN_T[]    = {0x2F, 0x38, 0x01, 0x2F, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_WOULDN_T[]  = {0x1B, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_COULDN_T[]  = {0x30, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_SHOULDN_T[] = {0x29, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_MUSTN_T[]   = {0x18, 0x38, 0x07, 0x27, 0x05, 0x19, 0x2E};
static const uint8_t EnglishSpelling_kWord_NEEDN_T[]   = {0x19, 0x38, 0x00, 0x2F, 0x05, 0x19, 0x2E};
//    Common contractions
static const uint8_t EnglishSpelling_kWord_THAT_S[]  = {0x26, 0x38, 0x03, 0x2E, 0x27};
static const uint8_t EnglishSpelling_kWord_WHAT_S[]  = {0x1B, 0x38, 0x07, 0x2E, 0x27};
static const uint8_t EnglishSpelling_kWord_THERE_S[] = {0x26, 0x38, 0x02, 0x1D, 0x28};
static const uint8_t EnglishSpelling_kWord_HERE_S[]  = {0x2B, 0x38, 0x01, 0x1D, 0x28};
static const uint8_t EnglishSpelling_kWord_WHERE_S[] = {0x1B, 0x38, 0x02, 0x1D, 0x28};
static const uint8_t EnglishSpelling_kWord_HOW_S[]   = {0x2B, 0x38, 0x0F, 0x28};
static const uint8_t EnglishSpelling_kWord_WHO_S[]   = {0x2B, 0x38, 0x0B, 0x28};
static const uint8_t EnglishSpelling_kWord_WHO_D[]   = {0x2B, 0x38, 0x0B, 0x2F};
static const uint8_t EnglishSpelling_kWord_WHO_LL[]  = {0x2B, 0x38, 0x0B, 0x1E};

#define NW(key, arr) {key, arr, sizeof(arr)}
static const EnglishSpelling_Entry EnglishSpelling_kWords[] = {
    //    Digits
    NW("ZERO", EnglishSpelling_kWord_ZERO),
    NW("ONE", EnglishSpelling_kWord_ONE),
    NW("TWO", EnglishSpelling_kWord_TWO),
    NW("THREE", EnglishSpelling_kWord_THREE),
    NW("FOUR", EnglishSpelling_kWord_FOUR),
    NW("FIVE", EnglishSpelling_kWord_FIVE),
    NW("SIX", EnglishSpelling_kWord_SIX),
    NW("SEVEN", EnglishSpelling_kWord_SEVEN),
    NW("EIGHT", EnglishSpelling_kWord_EIGHT),
    NW("NINE", EnglishSpelling_kWord_NINE),
    //    Teens
    NW("TEN", EnglishSpelling_kWord_TEN),
    NW("ELEVEN", EnglishSpelling_kWord_ELEVEN),
    NW("TWELVE", EnglishSpelling_kWord_TWELVE),
    NW("THIRTEEN", EnglishSpelling_kWord_THIRTEEN),
    NW("FOURTEEN", EnglishSpelling_kWord_FOURTEEN),
    NW("FIFTEEN", EnglishSpelling_kWord_FIFTEEN),
    NW("SIXTEEN", EnglishSpelling_kWord_SIXTEEN),
    NW("SEVENTEEN", EnglishSpelling_kWord_SEVENTEEN),
    NW("EIGHTEEN", EnglishSpelling_kWord_EIGHTEEN),
    NW("NINETEEN", EnglishSpelling_kWord_NINETEEN),
    //    Tens
    NW("TWENTY", EnglishSpelling_kWord_TWENTY),
    NW("THIRTY", EnglishSpelling_kWord_THIRTY),
    NW("FORTY", EnglishSpelling_kWord_FORTY),
    NW("FIFTY", EnglishSpelling_kWord_FIFTY),
    NW("SIXTY", EnglishSpelling_kWord_SIXTY),
    NW("SEVENTY", EnglishSpelling_kWord_SEVENTY),
    NW("EIGHTY", EnglishSpelling_kWord_EIGHTY),
    NW("NINETY", EnglishSpelling_kWord_NINETY),
    //    Large / misc number
    NW("HUNDRED", EnglishSpelling_kWord_HUNDRED),
    NW("THOUSAND", EnglishSpelling_kWord_THOUSAND),
    NW("MILLION", EnglishSpelling_kWord_MILLION),
    NW("BILLION", EnglishSpelling_kWord_BILLION),
    NW("OH", EnglishSpelling_kWord_OH),
    NW("POINT", EnglishSpelling_kWord_POINT),
    NW("AND", EnglishSpelling_kWord_AND),
    //    Currency / percent
    NW("DOLLAR", EnglishSpelling_kWord_DOLLAR),
    NW("DOLLARS", EnglishSpelling_kWord_DOLLARS),
    NW("CENT", EnglishSpelling_kWord_CENT),
    NW("CENTS", EnglishSpelling_kWord_CENTS),
    NW("PERCENT", EnglishSpelling_kWord_PERCENT),
    //    Ordinals
    NW("ZEROTH", EnglishSpelling_kWord_ZEROTH),
    NW("FIRST", EnglishSpelling_kWord_FIRST),
    NW("SECOND", EnglishSpelling_kWord_SECOND),
    NW("THIRD", EnglishSpelling_kWord_THIRD),
    NW("FOURTH", EnglishSpelling_kWord_FOURTH),
    NW("FIFTH", EnglishSpelling_kWord_FIFTH),
    NW("SIXTH", EnglishSpelling_kWord_SIXTH),
    NW("SEVENTH", EnglishSpelling_kWord_SEVENTH),
    NW("EIGHTH", EnglishSpelling_kWord_EIGHTH),
    NW("NINTH", EnglishSpelling_kWord_NINTH),
    NW("TENTH", EnglishSpelling_kWord_TENTH),
    NW("ELEVENTH", EnglishSpelling_kWord_ELEVENTH),
    NW("TWELFTH", EnglishSpelling_kWord_TWELFTH),
    NW("THIRTEENTH", EnglishSpelling_kWord_THIRTEENTH),
    NW("FOURTEENTH", EnglishSpelling_kWord_FOURTEENTH),
    NW("FIFTEENTH", EnglishSpelling_kWord_FIFTEENTH),
    NW("SIXTEENTH", EnglishSpelling_kWord_SIXTEENTH),
    NW("SEVENTEENTH", EnglishSpelling_kWord_SEVENTEENTH),
    NW("EIGHTEENTH", EnglishSpelling_kWord_EIGHTEENTH),
    NW("NINETEENTH", EnglishSpelling_kWord_NINETEENTH),
    NW("TWENTIETH", EnglishSpelling_kWord_TWENTIETH),
    NW("THIRTIETH", EnglishSpelling_kWord_THIRTIETH),
    NW("FORTIETH", EnglishSpelling_kWord_FORTIETH),
    NW("FIFTIETH", EnglishSpelling_kWord_FIFTIETH),
    NW("SIXTIETH", EnglishSpelling_kWord_SIXTIETH),
    NW("SEVENTIETH", EnglishSpelling_kWord_SEVENTIETH),
    NW("EIGHTIETH", EnglishSpelling_kWord_EIGHTIETH),
    NW("NINETIETH", EnglishSpelling_kWord_NINETIETH),
    //    Letter names (used by dotted abbreviation expansions)
    NW("AY", EnglishSpelling_kWord_AY),
    NW("BEE", EnglishSpelling_kWord_BEE),
    NW("SEE", EnglishSpelling_kWord_SEE),
    NW("DEE", EnglishSpelling_kWord_DEE),
    NW("EF", EnglishSpelling_kWord_EF),
    NW("EM", EnglishSpelling_kWord_EM),
    NW("PEE", EnglishSpelling_kWord_PEE),
    //    Dotted abbreviation expansions
    NW("THAT", EnglishSpelling_kWord_THAT),
    NW("IS", EnglishSpelling_kWord_IS),
    NW("FOR", EnglishSpelling_kWord_FOR),
    NW("EXAMPLE", EnglishSpelling_kWord_EXAMPLE),
    NW("POSTSCRIPT", EnglishSpelling_kWord_POSTSCRIPT),
    NW("WITH", EnglishSpelling_kWord_WITH),
    NW("REGARD", EnglishSpelling_kWord_REGARD),
    NW("TO", EnglishSpelling_kWord_TO),
    //    Titles
    NW("DOCTOR", EnglishSpelling_kWord_DOCTOR),
    NW("MISTER", EnglishSpelling_kWord_MISTER),
    NW("MISSUS", EnglishSpelling_kWord_MISSUS),
    NW("MISS", EnglishSpelling_kWord_MISS),
    NW("PROFESSOR", EnglishSpelling_kWord_PROFESSOR),
    NW("JUNIOR", EnglishSpelling_kWord_JUNIOR),
    NW("SENIOR", EnglishSpelling_kWord_SENIOR),
    //    Common abbreviation expansions
    NW("VERSUS", EnglishSpelling_kWord_VERSUS),
    NW("ETCETERA", EnglishSpelling_kWord_ETCETERA),
    NW("APPROXIMATELY", EnglishSpelling_kWord_APPROXIMATELY),
    NW("MAXIMUM", EnglishSpelling_kWord_MAXIMUM),
    NW("MINIMUM", EnglishSpelling_kWord_MINIMUM),
    NW("AVERAGE", EnglishSpelling_kWord_AVERAGE),
    NW("VOLUME", EnglishSpelling_kWord_VOLUME),
    NW("FIGURE", EnglishSpelling_kWord_FIGURE),
    NW("REFERENCE", EnglishSpelling_kWord_REFERENCE),
    NW("ESTABLISHED", EnglishSpelling_kWord_ESTABLISHED),
    NW("CONTINUED", EnglishSpelling_kWord_CONTINUED),
    NW("ABBREVIATION", EnglishSpelling_kWord_ABBREVIATION),
    NW("ATTRIBUTED", EnglishSpelling_kWord_ATTRIBUTED),
    NW("DISTRICT", EnglishSpelling_kWord_DISTRICT),
    NW("POPULATION", EnglishSpelling_kWord_POPULATION),
    NW("TEMPERATURE", EnglishSpelling_kWord_TEMPERATURE),
    NW("TECHNICAL", EnglishSpelling_kWord_TECHNICAL),
    NW("ELECTRIC", EnglishSpelling_kWord_ELECTRIC),
    //    Address
    NW("STREET", EnglishSpelling_kWord_STREET),
    NW("AVENUE", EnglishSpelling_kWord_AVENUE),
    NW("BOULEVARD", EnglishSpelling_kWord_BOULEVARD),
    NW("ROAD", EnglishSpelling_kWord_ROAD),
    NW("LANE", EnglishSpelling_kWord_LANE),
    //    Military
    NW("LIEUTENANT", EnglishSpelling_kWord_LIEUTENANT),
    NW("CAPTAIN", EnglishSpelling_kWord_CAPTAIN),
    NW("GENERAL", EnglishSpelling_kWord_GENERAL),
    NW("SERGEANT", EnglishSpelling_kWord_SERGEANT),
    NW("PRIVATE", EnglishSpelling_kWord_PRIVATE),
    NW("COLONEL", EnglishSpelling_kWord_COLONEL),
    NW("MAJOR", EnglishSpelling_kWord_MAJOR),
    NW("REVEREND", EnglishSpelling_kWord_REVEREND),
    //    Org
    NW("DEPARTMENT", EnglishSpelling_kWord_DEPARTMENT),
    NW("INCORPORATED", EnglishSpelling_kWord_INCORPORATED),
    NW("CORPORATION", EnglishSpelling_kWord_CORPORATION),
    NW("GOVERNMENT", EnglishSpelling_kWord_GOVERNMENT),
    NW("DIVISION", EnglishSpelling_kWord_DIVISION),
    NW("INTERNATIONAL", EnglishSpelling_kWord_INTERNATIONAL),
    NW("NATIONAL", EnglishSpelling_kWord_NATIONAL),
    NW("ASSOCIATION", EnglishSpelling_kWord_ASSOCIATION),
    NW("ADMINISTRATION", EnglishSpelling_kWord_ADMINISTRATION),
    NW("ASSISTANT", EnglishSpelling_kWord_ASSISTANT),
    NW("MANAGER", EnglishSpelling_kWord_MANAGER),
    NW("DIRECTOR", EnglishSpelling_kWord_DIRECTOR),
    //    Months
    NW("JANUARY", EnglishSpelling_kWord_JANUARY),
    NW("FEBRUARY", EnglishSpelling_kWord_FEBRUARY),
    NW("MARCH", EnglishSpelling_kWord_MARCH),
    NW("APRIL", EnglishSpelling_kWord_APRIL),
    NW("JUNE", EnglishSpelling_kWord_JUNE),
    NW("JULY", EnglishSpelling_kWord_JULY),
    NW("AUGUST", EnglishSpelling_kWord_AUGUST),
    NW("SEPTEMBER", EnglishSpelling_kWord_SEPTEMBER),
    NW("OCTOBER", EnglishSpelling_kWord_OCTOBER),
    NW("NOVEMBER", EnglishSpelling_kWord_NOVEMBER),
    NW("DECEMBER", EnglishSpelling_kWord_DECEMBER),
    //    I-contractions
    NW("I'M", EnglishSpelling_kWord_I_M),
    NW("I'LL", EnglishSpelling_kWord_I_LL),
    NW("I'VE", EnglishSpelling_kWord_I_VE),
    NW("I'D", EnglishSpelling_kWord_I_D),
    //    YOU-contractions
    NW("YOU'RE", EnglishSpelling_kWord_YOU_RE),
    NW("YOU'LL", EnglishSpelling_kWord_YOU_LL),
    NW("YOU'VE", EnglishSpelling_kWord_YOU_VE),
    NW("YOU'D", EnglishSpelling_kWord_YOU_D),
    //    HE-contractions
    NW("HE'S", EnglishSpelling_kWord_HE_S),
    NW("HE'D", EnglishSpelling_kWord_HE_D),
    NW("HE'LL", EnglishSpelling_kWord_HE_LL),
    //    SHE-contractions
    NW("SHE'S", EnglishSpelling_kWord_SHE_S),
    NW("SHE'D", EnglishSpelling_kWord_SHE_D),
    NW("SHE'LL", EnglishSpelling_kWord_SHE_LL),
    //    WE-contractions
    NW("WE'RE", EnglishSpelling_kWord_WE_RE),
    NW("WE'VE", EnglishSpelling_kWord_WE_VE),
    NW("WE'D", EnglishSpelling_kWord_WE_D),
    NW("WE'LL", EnglishSpelling_kWord_WE_LL),
    //    THEY-contractions
    NW("THEY'RE", EnglishSpelling_kWord_THEY_RE),
    NW("THEY'VE", EnglishSpelling_kWord_THEY_VE),
    NW("THEY'D", EnglishSpelling_kWord_THEY_D),
    NW("THEY'LL", EnglishSpelling_kWord_THEY_LL),
    //    Negation contractions
    NW("ISN'T", EnglishSpelling_kWord_ISN_T),
    NW("AREN'T", EnglishSpelling_kWord_AREN_T),
    NW("WASN'T", EnglishSpelling_kWord_WASN_T),
    NW("WEREN'T", EnglishSpelling_kWord_WEREN_T),
    NW("HASN'T", EnglishSpelling_kWord_HASN_T),
    NW("HAVEN'T", EnglishSpelling_kWord_HAVEN_T),
    NW("HADN'T", EnglishSpelling_kWord_HADN_T),
    NW("DOESN'T", EnglishSpelling_kWord_DOESN_T),
    NW("DIDN'T", EnglishSpelling_kWord_DIDN_T),
    NW("WOULDN'T", EnglishSpelling_kWord_WOULDN_T),
    NW("COULDN'T", EnglishSpelling_kWord_COULDN_T),
    NW("SHOULDN'T", EnglishSpelling_kWord_SHOULDN_T),
    NW("MUSTN'T", EnglishSpelling_kWord_MUSTN_T),
    NW("NEEDN'T", EnglishSpelling_kWord_NEEDN_T),
    //    Common contractions
    NW("THAT'S", EnglishSpelling_kWord_THAT_S),
    NW("WHAT'S", EnglishSpelling_kWord_WHAT_S),
    NW("THERE'S", EnglishSpelling_kWord_THERE_S),
    NW("HERE'S", EnglishSpelling_kWord_HERE_S),
    NW("WHERE'S", EnglishSpelling_kWord_WHERE_S),
    NW("HOW'S", EnglishSpelling_kWord_HOW_S),
    NW("WHO'S", EnglishSpelling_kWord_WHO_S),
    NW("WHO'D", EnglishSpelling_kWord_WHO_D),
    NW("WHO'LL", EnglishSpelling_kWord_WHO_LL),
};
#undef NW

uint8_t* EnglishSpelling_SpellOut(const char* upper, size_t length) {
	uint8_t* buf = NULL;
	for(size_t i = 0; i < length; i++) {
		char c = upper[i];
		if(c < 'A' || c > 'Z') {
			continue;
		}
		if(buf == NULL) {
			arrput(buf, kOpWord);
		}
		const EnglishSpelling_Entry* entry = &EnglishSpelling_kLetters[c - 'A'];
		for(size_t k = 0; k < entry->len; k++) {
			arrput(buf, entry->data[k]);
		}
	}
	return buf;
}

const uint8_t* EnglishSpelling_Word(const char* word, size_t length, size_t* phonemeCount) {
	for(size_t k = 0; k < sizeof(EnglishSpelling_kWords) / sizeof(EnglishSpelling_kWords[0]); k++) {
		const EnglishSpelling_Entry* e = &EnglishSpelling_kWords[k];
		if(strlen(e->key) == length && memcmp(e->key, word, length) == 0) {
			*phonemeCount = e->len;
			return e->data;
		}
	}
	return NULL;
}
