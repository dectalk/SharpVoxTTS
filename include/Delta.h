#ifndef SHARPVOX_DELTA_H
#define SHARPVOX_DELTA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Rule language after Hertz, Kadin and Karplus 1985 and Hertz 1990. An utterance is a set of parallel
// streams of tokens tied together at shared sync marks, and rules match and rewrite across them.

typedef struct {
	uint16_t Name;	// for DeltaProgram_Text, 0 when only features or value matter
	float	 Value; // numeric streams
	uint32_t Features;
} Delta_Token;

// Rules packed by data/compile_delta.py, run in place
typedef struct {
	const uint8_t* Data;
	const uint8_t* Elements;
	const uint8_t* Code;
	const uint8_t* End;
	uint8_t	       Streams, Pointers;
} DeltaProgram;

// False when data is not a packed program of this version. Data has to outlive the program.
bool	    DeltaProgram_Open(DeltaProgram* p, const uint8_t* data, size_t size);
const char* DeltaProgram_Text(const DeltaProgram* p, uint16_t name);
int32_t	    DeltaProgram_Stream(const DeltaProgram* p, const char* name);
uint32_t    DeltaProgram_Feature(const DeltaProgram* p, int32_t stream, const char* name);
// Token a stream's declaration gives name, false when it has none
bool DeltaProgram_Token(const DeltaProgram* p, int32_t stream, const char* name, size_t length, Delta_Token* out);

typedef struct {
	int16_t Next, Prev, Token; // of one sync mark in one stream, token is the one after it
} Delta_Link;

typedef struct {
	const DeltaProgram* Program;
	Delta_Link*	    Links; // marks by streams
	Delta_Token*	    Tokens;
	int16_t*	    Pointers;
	uint8_t*	    Seen;
	int16_t*	    Stack;
	int16_t		    MatchEnd;
	int32_t		    Steps;
	const char*	    Error; // NULL while all is well
} DeltaState;

// Zero the state before its first Start, later ones reuse its memory
void Delta_Start(DeltaState* s, const DeltaProgram* p);
// Input is added left to right. A step ends every token added since the last one at a shared sync mark.
void Delta_Step(DeltaState* s);
// Adds a token to a stream, reaching from the end of that stream's last token
void Delta_Put(DeltaState* s, int32_t stream, Delta_Token token);
// Runs the rules, false with Error filled in
bool Delta_Run(DeltaState* s);
// Walks a stream's tokens, start with *mark 0. Returns NULL after the last one.
const Delta_Token* Delta_Next(const DeltaState* s, int32_t stream, int32_t* mark);
void		   Delta_Free(DeltaState* s);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_DELTA_H
