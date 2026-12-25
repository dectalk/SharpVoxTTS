#include "../include/Delta.h"
#include "../include/stb_ds.h"

#include <string.h>

enum {
	Delta_kLeft	= 0, // first and last mark, in every stream
	Delta_kRight	= 1,
	Delta_kNone	= -1,
	Delta_kOut	= -2, // mark is not in this stream
	Delta_kMaxSteps = 2000000,
};

// Bytecode of data/compile_delta.py, offsets count from the start of the file (all little-endian)
//   0 magic "DLTA", 4 u8 version, 5 u8 streams, 6 u8 pointers, 8 u16 stream, 10 u16 element, 12 u16 code offsets, 16 u32 size
enum {
	Delta_kHeaderSize  = 20,
	Delta_kVersion	   = 1,
	Delta_kStreamSize  = 6, // u16 name, u8 numeric, u8 features, u16 entries, then u16 names and the entries
	Delta_kEntrySize   = 6, // u16 name, u32 features
	Delta_kElementSize = 12, // u8 kind, u8 stream, u16 name, u32 needed features or f32 value, u32 banned features
};

// Pattern codes, anything lower is an element
enum { Delta_kExtended = 239, Delta_kCapture, Delta_kPosition, Delta_kSplit, Delta_kJump, Delta_kTargetEnd, Delta_kNoElement = 255 };

enum { Delta_kMatchName, Delta_kMatchValue, Delta_kMatchFeatures, Delta_kMatchEdge };
enum { Delta_kAtPointer, Delta_kAtLeft, Delta_kAtRight };
enum { Delta_kTestPattern, Delta_kTestAnd, Delta_kTestOr, Delta_kTestNot, Delta_kTestAlways };
enum { Delta_kIf, Delta_kForAll, Delta_kInsert, Delta_kDelete, Delta_kMark, Delta_kConvert, Delta_kRewrite };

// Code lengths of short rules share one byte
enum { Delta_kMaxRight = 7, Delta_kMaxOut = 6, Delta_kLongRule = 6 * Delta_kMaxRight * Delta_kMaxOut };

typedef struct {
	const uint8_t* Left;
	const uint8_t* Right;
	const uint8_t* Out;
	const uint8_t* End;
} Delta_Rule;

static uint32_t Delta_ReadU16(const uint8_t* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t Delta_ReadU32(const uint8_t* p) {
	return Delta_ReadU16(p) | (Delta_ReadU16(p + 2) << 16);
}

// Start and end of a code block behind its length, moves *pc past it
static const uint8_t* Delta_ReadBlock(const uint8_t** pc, const uint8_t** end) {
	const uint8_t* start = *pc + 2;
	*end		     = start + Delta_ReadU16(*pc);
	*pc		     = *end;
	return start;
}

bool DeltaProgram_Open(DeltaProgram* p, const uint8_t* data, size_t size) {
	memset(p, 0, sizeof(*p));
	if(data == NULL || size < Delta_kHeaderSize || memcmp(data, "DLTA", 4) != 0 || data[4] != Delta_kVersion || Delta_ReadU32(data + 16) != size) {
		return false;
	}
	p->Data	    = data;
	p->Streams  = data[5];
	p->Pointers = data[6];
	p->Elements = data + Delta_ReadU16(data + 10);
	p->Code	    = data + Delta_ReadU16(data + 12);
	p->End	    = data + size;
	return true;
}

const char* DeltaProgram_Text(const DeltaProgram* p, uint16_t name) {
	return (const char*)p->Data + name;
}

static bool DeltaProgram_Is(const DeltaProgram* p, const uint8_t* name, const char* text, size_t length) {
	const char* t = DeltaProgram_Text(p, (uint16_t)Delta_ReadU16(name));
	return strncmp(t, text, length) == 0 && t[length] == 0;
}

static const uint8_t* DeltaProgram_StreamAt(const DeltaProgram* p, int32_t stream) {
	const uint8_t* s = p->Data + Delta_ReadU16(p->Data + 8);
	for(; stream > 0; stream--) {
		s += Delta_kStreamSize + s[3] * 2 + Delta_ReadU16(s + 4) * Delta_kEntrySize;
	}
	return s;
}

int32_t DeltaProgram_Stream(const DeltaProgram* p, const char* name) {
	for(int32_t i = 0; i < p->Streams; i++) {
		if(DeltaProgram_Is(p, DeltaProgram_StreamAt(p, i), name, strlen(name))) {
			return i;
		}
	}
	return Delta_kNone;
}

uint32_t DeltaProgram_Feature(const DeltaProgram* p, int32_t stream, const char* name) {
	const uint8_t* s = DeltaProgram_StreamAt(p, stream);
	for(int32_t i = 0; i < s[3]; i++) {
		if(DeltaProgram_Is(p, s + Delta_kStreamSize + i * 2, name, strlen(name))) {
			return (uint32_t)1 << i;
		}
	}
	return 0;
}

bool DeltaProgram_Token(const DeltaProgram* p, int32_t stream, const char* name, size_t length, Delta_Token* out) {
	const uint8_t* s = DeltaProgram_StreamAt(p, stream);
	const uint8_t* e = s + Delta_kStreamSize + s[3] * 2;
	for(uint32_t n = Delta_ReadU16(s + 4); n > 0; n--, e += Delta_kEntrySize) {
		if(DeltaProgram_Is(p, e, name, length)) {
			*out = (Delta_Token){(uint16_t)Delta_ReadU16(e), 0.0f, Delta_ReadU32(e + 2)};
			return true;
		}
	}
	return false;
}

static void Delta_RunError(DeltaState* s, const char* what) {
	if(s->Error == NULL) {
		s->Error = what;
	}
	// no further match succeeds
	s->Steps = Delta_kMaxSteps;
}

static Delta_Link* Delta_At(const DeltaState* s, int32_t mark, int32_t stream) {
	return &s->Links[mark * s->Program->Streams + stream];
}

static bool Delta_In(const DeltaState* s, int32_t mark, int32_t stream) {
	return Delta_At(s, mark, stream)->Prev != Delta_kOut;
}

static int32_t Delta_NewMark(DeltaState* s) {
	ptrdiff_t  streams = s->Program->Streams;
	int32_t	   mark	   = (int32_t)(arrlen(s->Links) / streams);
	Delta_Link out	   = {Delta_kOut, Delta_kOut, Delta_kNone};
	if(mark == INT16_MAX) {
		Delta_RunError(s, "utterance is too long");
		return Delta_kRight;
	}
	for(ptrdiff_t i = 0; i < streams; i++) {
		arrput(s->Links, out);
	}
	return mark;
}

static int16_t Delta_NewToken(DeltaState* s, Delta_Token t) {
	if(arrlen(s->Tokens) == INT16_MAX) {
		Delta_RunError(s, "utterance is too long");
		return Delta_kNone;
	}
	arrput(s->Tokens, t);
	return (int16_t)(arrlen(s->Tokens) - 1);
}

// Puts mark after prev with token between them. What followed prev now follows mark.
static void Delta_LinkMark(DeltaState* s, int32_t stream, int32_t prev, int32_t mark, int16_t token) {
	Delta_Link* p = Delta_At(s, prev, stream);
	Delta_Link* m = Delta_At(s, mark, stream);
	if(m->Prev != Delta_kOut) {
		return; // out of marks
	}
	*m				    = (Delta_Link){p->Next, (int16_t)prev, p->Token};
	Delta_At(s, m->Next, stream)->Prev = (int16_t)mark;
	p->Next				    = (int16_t)mark;
	p->Token			    = token;
}

// Nearest mark of a stream at or before mark, or at or after it, found through every stream they share
static int32_t Delta_Context(DeltaState* s, int32_t mark, int32_t stream, bool forward) {
	if(Delta_In(s, mark, stream)) {
		return mark;
	}
	enum { kVisited = 1, kHit = 2 };
	ptrdiff_t streams = s->Program->Streams, marks = arrlen(s->Links) / streams;
	int32_t	  from = forward ? Delta_kLeft : Delta_kRight, last = forward ? Delta_kRight : Delta_kLeft;
	arrsetlen(s->Seen, (size_t)marks);
	memset(s->Seen, 0, (size_t)marks);
	arrsetlen(s->Stack, 0);
	arrput(s->Stack, (int16_t)mark);
	s->Seen[mark] = kVisited;
	while(arrlen(s->Stack) > 0) {
		int32_t x = arrpop(s->Stack);
		for(int32_t i = 0; i < streams; i++) {
			const Delta_Link* l = Delta_At(s, x, i);
			int32_t		  y = forward ? l->Next : l->Prev;
			if(y < 0 || s->Seen[y] != 0) {
				continue;
			}
			s->Seen[y] = Delta_In(s, y, stream) ? kHit : kVisited;
			if(s->Seen[y] == kVisited) {
				arrput(s->Stack, (int16_t)y);
			}
		}
	}
	while(from != last && s->Seen[from] != kHit) {
		from = forward ? Delta_At(s, from, stream)->Next : Delta_At(s, from, stream)->Prev;
	}
	return from;
}

// Adds mark to a stream, which needs a gap there
static bool Delta_Project(DeltaState* s, int32_t stream, int32_t mark) {
	if(Delta_In(s, mark, stream)) {
		return true;
	}
	int32_t l = Delta_Context(s, mark, stream, false), r = Delta_Context(s, mark, stream, true);
	if(Delta_At(s, l, stream)->Next != r || Delta_At(s, l, stream)->Token >= 0) {
		Delta_RunError(s, "mark falls inside a token or out of order");
		return false;
	}
	Delta_LinkMark(s, stream, l, mark, Delta_kNone);
	return true;
}

// Steps over gaps from mark, returns the last mark reached before a token or the end
static int32_t Delta_SkipGaps(const DeltaState* s, int32_t mark, int32_t stream, bool forward, int32_t stop) {
	int32_t end = forward ? Delta_kRight : Delta_kLeft;
	while(mark != stop && mark != end && Delta_In(s, mark, stream)) {
		const Delta_Link* l    = Delta_At(s, mark, stream);
		int32_t		  next = forward ? l->Next : l->Prev;
		if((forward ? l->Token : Delta_At(s, next, stream)->Token) >= 0) {
			break;
		}
		mark = next;
	}
	return mark;
}

// Reads a pointer's mark, or the nearest mark of a stream beside it. Unread positions are passed with run false.
static int32_t Delta_ReadPosition(DeltaState* s, const uint8_t** pc, bool run) {
	uint8_t where  = *(*pc)++;
	uint8_t stream = where >> 6 != Delta_kAtPointer ? *(*pc)++ : 0;
	if(!run) {
		return Delta_kLeft;
	}
	int32_t m = s->Pointers[where & 63];
	if(m < 0) {
		Delta_RunError(s, "pointer is not set");
		return Delta_kLeft;
	}
	return where >> 6 == Delta_kAtPointer ? m : Delta_Context(s, m, stream, where >> 6 == Delta_kAtRight);
}

static const uint8_t* Delta_ReadElement(const DeltaProgram* p, const uint8_t** pc) {
	uint32_t i = *(*pc)++;
	if(i == Delta_kExtended) {
		i += *(*pc)++;
	}
	return p->Elements + i * Delta_kElementSize;
}

static bool Delta_MatchToken(const uint8_t* e, const Delta_Token* t) {
	switch(e[0]) {
	case Delta_kMatchName: return t->Name == Delta_ReadU16(e + 2);
	case Delta_kMatchValue: {
		uint32_t bits = Delta_ReadU32(e + 4);
		float	 value;
		memcpy(&value, &bits, sizeof(value));
		return t->Value == value;
	}
	default: {
		uint32_t need = Delta_ReadU32(e + 4);
		return (t->Features & need) == need && (t->Features & Delta_ReadU32(e + 8)) == 0;
	}
	}
}

// Matches the code between pc and stop, trying the later branches of a split when what follows the first fails
static bool Delta_Match(DeltaState* s, const uint8_t* pc, const uint8_t* stop, int32_t mark, bool forward) {
	const int32_t end = forward ? Delta_kRight : Delta_kLeft;
	while(pc < stop) {
		if(s->Steps >= Delta_kMaxSteps) {
			Delta_RunError(s, "too many steps");
			return false;
		}
		s->Steps++;
		switch(*pc) {
		case Delta_kCapture: {
			int16_t* pointer = &s->Pointers[pc[1]];
			int16_t	 old	 = *pointer;
			*pointer	 = (int16_t)mark;
			if(Delta_Match(s, pc + 2, stop, mark, forward)) {
				return true;
			}
			*pointer = old;
			return false;
		}
		case Delta_kPosition: {
			uint8_t stream = pc[1];
			pc += 2;
			int32_t want = Delta_ReadPosition(s, &pc, true);
			if(Delta_SkipGaps(s, mark, stream, forward, want) != want) {
				return false;
			}
			break;
		}
		case Delta_kSplit:
			if(Delta_Match(s, pc + 2, stop, mark, forward)) {
				return true;
			}
			pc += 2 + pc[1];
			break;
		case Delta_kJump: pc += 2 + pc[1]; break;
		case Delta_kTargetEnd:
			s->MatchEnd = (int16_t)mark;
			pc++;
			break;
		default: {
			const uint8_t* e      = Delta_ReadElement(s->Program, &pc);
			const int32_t  stream = e[1];
			if(e[0] == Delta_kMatchEdge) {
				if(Delta_SkipGaps(s, mark, stream, forward, end) != end) {
					return false;
				}
				break;
			}
			mark = Delta_SkipGaps(s, mark, stream, forward, Delta_kNone);
			if(mark == end || !Delta_In(s, mark, stream)) {
				return false;
			}
			const Delta_Link* l    = Delta_At(s, mark, stream);
			int32_t		  next = forward ? l->Next : l->Prev;
			if(!Delta_MatchToken(e, &s->Tokens[forward ? l->Token : Delta_At(s, next, stream)->Token])) {
				return false;
			}
			mark = next;
		}
		}
	}
	return true;
}

// Moves *pc past the test, which only runs with run true
static bool Delta_Test(DeltaState* s, const uint8_t** pc, bool run) {
	switch(*(*pc)++) {
	case Delta_kTestAlways: return run;
	case Delta_kTestNot: return !Delta_Test(s, pc, run) && run;
	case Delta_kTestAnd: {
		bool a = Delta_Test(s, pc, run);
		return Delta_Test(s, pc, a);
	}
	case Delta_kTestOr: {
		bool a = Delta_Test(s, pc, run);
		return Delta_Test(s, pc, run && !a) || a;
	}
	default: {
		int32_t	       m     = Delta_ReadPosition(s, pc, run);
		const uint8_t* left  = *pc + 2;
		const uint8_t* right = left + (*pc)[0];
		const uint8_t* end   = right + (*pc)[1];
		*pc		     = end;
		return run && Delta_Match(s, left, right, m, false) && Delta_Match(s, right, end, m, true);
	}
	}
}

static int16_t Delta_MakeToken(DeltaState* s, const uint8_t** pc) {
	const uint8_t* e    = Delta_ReadElement(s->Program, pc);
	uint32_t       bits = Delta_ReadU32(e + 4);
	Delta_Token    t    = {(uint16_t)Delta_ReadU16(e + 2), 0.0f, 0};
	if(e[0] == Delta_kMatchValue) {
		memcpy(&t.Value, &bits, sizeof(t.Value));
	} else {
		t.Features = bits;
	}
	return Delta_NewToken(s, t);
}

// Replaces what a stream holds between two marks by the tokens listed from pc to end
static void Delta_Replace(DeltaState* s, int32_t stream, int32_t from, int32_t to, const uint8_t* pc, const uint8_t* end) {
	if(from == to || !Delta_Project(s, stream, from) || !Delta_Project(s, stream, to)) {
		return;
	}
	for(int32_t m = from; m != to; m = Delta_At(s, m, stream)->Next) {
		if(m == Delta_kRight) {
			Delta_RunError(s, "range runs backwards");
			return;
		}
	}
	for(int32_t m = Delta_At(s, from, stream)->Next; m != to;) {
		Delta_Link* l	 = Delta_At(s, m, stream);
		int32_t	    next = l->Next;
		*l		 = (Delta_Link){Delta_kOut, Delta_kOut, Delta_kNone};
		m		 = next;
	}
	Delta_At(s, from, stream)->Next	 = (int16_t)to;
	Delta_At(s, from, stream)->Token = Delta_kNone;
	Delta_At(s, to, stream)->Prev	 = (int16_t)from;
	while(pc < end) {
		int16_t t = Delta_MakeToken(s, &pc);
		if(pc == end) {
			Delta_At(s, from, stream)->Token = t;
		} else {
			int32_t m = Delta_NewMark(s);
			Delta_LinkMark(s, stream, from, m, t);
			from = m;
		}
	}
}

// Adds tokens on one side of a mark, between it and what was there
static void Delta_InsertBeside(DeltaState* s, int32_t stream, int32_t mark, const uint8_t* pc, const uint8_t* end, bool after) {
	if(mark == (after ? Delta_kRight : Delta_kLeft)) {
		Delta_RunError(s, "nothing fits outside the utterance");
		return;
	}
	if(!Delta_Project(s, stream, mark)) {
		return;
	}
	while(pc < end) {
		int16_t t = Delta_MakeToken(s, &pc);
		int32_t m = Delta_NewMark(s);
		if(after) {
			Delta_LinkMark(s, stream, mark, m, t);
			mark = m;
		} else {
			int32_t prev = Delta_At(s, mark, stream)->Prev;
			Delta_LinkMark(s, stream, prev, m, Delta_At(s, prev, stream)->Token);
			Delta_At(s, m, stream)->Token = t;
		}
	}
}

// Rule at pc, the next one starts at its End
static Delta_Rule Delta_ReadRule(const uint8_t* pc) {
	uint32_t head = *pc++, left, right, out;
	if(head < Delta_kLongRule) {
		out   = head % Delta_kMaxOut;
		right = head / Delta_kMaxOut % Delta_kMaxRight;
		left  = head / (Delta_kMaxOut * Delta_kMaxRight);
	} else {
		left  = pc[0];
		right = pc[1];
		out   = pc[2];
		pc += 3;
	}
	return (Delta_Rule){pc, pc + left, pc + left + right, pc + left + right + out};
}

// next is where its right side starts, past the element its group already matched
static bool Delta_RuleApplies(DeltaState* s, const Delta_Rule* r, int32_t mark, int32_t next) {
	s->MatchEnd = (int16_t)next;
	return Delta_Match(s, r->Left, r->Right, mark, false) && Delta_Match(s, r->Right, r->Out, next, true);
}

// Puts a rule's tokens where its target matched, returns where matching goes on
static int32_t Delta_ApplyRule(DeltaState* s, const Delta_Rule* r, int32_t from, int32_t to, int32_t mark, int32_t next) {
	if(s->MatchEnd == mark) {
		Delta_InsertBeside(s, to, mark, r->Out, r->End, mark != Delta_kRight);
		return next;
	}
	next = s->MatchEnd;
	if(!Delta_In(s, next, from)) {
		Delta_RunError(s, "rule ends inside a token of its stream");
		return Delta_kRight;
	}
	Delta_Replace(s, to, mark, next, r->Out, r->End);
	return next;
}

// Left to right, first matching rule wins and its target is consumed
static void Delta_Convert(DeltaState* s, int32_t from, int32_t to, const uint8_t* groups, const uint8_t* end) {
	for(int32_t m = Delta_kLeft; m != Delta_kRight && s->Error == NULL;) {
		Delta_Link at	= *Delta_At(s, m, from);
		int32_t	   next = at.Next;
		bool	   done = at.Token < 0;
		for(const uint8_t* pc = groups; pc < end && !done;) {
			// neighbouring rules that start with the same element are skipped together
			bool	       any  = *pc == Delta_kNoElement;
			const uint8_t* e    = any ? pc++ : Delta_ReadElement(s->Program, &pc);
			const uint8_t* stop;
			const uint8_t* rule = Delta_ReadBlock(&pc, &stop);
			if(!any && !Delta_MatchToken(e, &s->Tokens[at.Token])) {
				continue;
			}
			while(rule < stop && !done) {
				Delta_Rule r = Delta_ReadRule(rule);
				rule	     = r.End;
				if(Delta_RuleApplies(s, &r, m, any ? m : at.Next)) {
					next = Delta_ApplyRule(s, &r, from, to, m, next);
					done = true;
				}
			}
		}
		if(!done) {
			Delta_Project(s, to, m);
			Delta_Project(s, to, next);
		}
		m = next;
	}
}

// Each rule in turn over the whole stream. A rule without a target adds tokens between marks.
static void Delta_Rewrite(DeltaState* s, int32_t stream, const uint8_t* rules, const uint8_t* end) {
	while(rules < end) {
		Delta_Rule r = Delta_ReadRule(rules);
		rules	     = r.End;
		for(int32_t m = Delta_kLeft; m >= 0 && s->Error == NULL;) {
			int32_t next = Delta_At(s, m, stream)->Next;
			m	     = Delta_RuleApplies(s, &r, m, m) ? Delta_ApplyRule(s, &r, stream, stream, m, next) : next;
		}
	}
}

// Runs the statements between pc and end
static void Delta_Execute(DeltaState* s, const uint8_t* pc, const uint8_t* end) {
	while(pc < end && s->Error == NULL) {
		const uint8_t* stop;
		uint8_t	       kind = *pc++;
		if(kind == Delta_kIf) {
			const uint8_t* k = Delta_ReadBlock(&pc, &stop);
			for(bool done = false; k < stop && !done;) {
				const uint8_t* to;
				done		     = Delta_Test(s, &k, true);
				const uint8_t* block = Delta_ReadBlock(&k, &to);
				if(done) {
					Delta_Execute(s, block, to);
				}
			}
			continue;
		}
		int32_t stream = *pc++;
		if(kind == Delta_kConvert) {
			int32_t	       to    = *pc++;
			const uint8_t* rules = Delta_ReadBlock(&pc, &stop);
			Delta_Convert(s, stream, to, rules, stop);
			continue;
		}
		if(kind == Delta_kRewrite) {
			const uint8_t* rules = Delta_ReadBlock(&pc, &stop);
			Delta_Rewrite(s, stream, rules, stop);
			continue;
		}
		if(kind == Delta_kForAll) {
			uint8_t	       pointer = *pc++;
			const uint8_t* body    = Delta_ReadBlock(&pc, &stop);
			for(int32_t m = Delta_kLeft; m != Delta_kRight && s->Error == NULL;) {
				if(Delta_At(s, m, stream)->Token >= 0) {
					const uint8_t *k = body, *to;
					s->Pointers[pointer] = (int16_t)m;
					bool	       yes   = Delta_Test(s, &k, true);
					const uint8_t* block = Delta_ReadBlock(&k, &to);
					if(yes) {
						Delta_Execute(s, block, to);
					}
				}
				m = Delta_In(s, m, stream) ? Delta_At(s, m, stream)->Next : Delta_Context(s, m, stream, true);
			}
			continue;
		}
		// the rest work on a range, open where a side has no pointer
		uint8_t sides = *pc++;
		int32_t a     = (sides & 1) != 0 ? Delta_ReadPosition(s, &pc, true) : Delta_kLeft;
		int32_t b     = (sides & 2) != 0 ? Delta_ReadPosition(s, &pc, true) : Delta_kRight;
		if(kind == Delta_kInsert) {
			const uint8_t* tokens = pc + 1;
			pc		      = tokens + *pc;
			if(sides != 3) {
				Delta_InsertBeside(s, stream, sides == 1 ? a : b, tokens, pc, sides == 1);
			} else if(a == b) {
				Delta_RunError(s, "empty range");
			} else {
				Delta_Replace(s, stream, a, b, tokens, pc);
			}
		} else if(kind == Delta_kDelete) {
			Delta_Replace(s, stream, a, b, pc, pc);
		} else {
			uint32_t set = Delta_ReadU32(pc), drop = Delta_ReadU32(pc + 4);
			pc += 8;
			b = Delta_Context(s, b, stream, false);
			for(int32_t m = Delta_Context(s, a, stream, true); m != b && m != Delta_kRight; m = Delta_At(s, m, stream)->Next) {
				int16_t t = Delta_At(s, m, stream)->Token;
				if(t >= 0) {
					s->Tokens[t].Features = (s->Tokens[t].Features & ~drop) | set;
				}
			}
		}
	}
}

void Delta_Start(DeltaState* s, const DeltaProgram* p) {
	s->Program = p;
	s->Error	= NULL;
	arrsetlen(s->Links, 0);
	arrsetlen(s->Tokens, 0);
	arrsetlen(s->Pointers, 0);
	for(int32_t i = 0; i < p->Pointers; i++) {
		arrput(s->Pointers, i < 2 ? (int16_t)i : Delta_kNone);
	}
	for(int32_t side = Delta_kLeft; side <= Delta_kRight; side++) {
		Delta_Link l = {side == Delta_kLeft ? Delta_kRight : Delta_kNone, side == Delta_kLeft ? Delta_kNone : Delta_kLeft, Delta_kNone};
		for(int32_t i = 0; i < p->Streams; i++) {
			arrput(s->Links, l);
		}
	}
}

void Delta_Step(DeltaState* s) {
	int32_t mark = Delta_kNone;
	for(int32_t i = 0; i < s->Program->Streams; i++) {
		int32_t prev  = Delta_At(s, Delta_kRight, i)->Prev;
		int16_t token = Delta_At(s, prev, i)->Token;
		if(token >= 0) {
			mark = mark < 0 ? Delta_NewMark(s) : mark;
			Delta_LinkMark(s, i, prev, mark, token);
			Delta_At(s, mark, i)->Token = Delta_kNone;
		}
	}
}

void Delta_Put(DeltaState* s, int32_t stream, Delta_Token token) {
	int16_t t	 = Delta_NewToken(s, token);
	Delta_Link* last = Delta_At(s, Delta_At(s, Delta_kRight, stream)->Prev, stream);
	if(last->Token >= 0) {
		Delta_RunError(s, "token added without a step");
	}
	last->Token = t;
}

bool Delta_Run(DeltaState* s) {
	s->Steps = 0;
	Delta_Execute(s, s->Program->Code, s->Program->End);
	return s->Error == NULL;
}

const Delta_Token* Delta_Next(const DeltaState* s, int32_t stream, int32_t* mark) {
	while(*mark != Delta_kRight) {
		const Delta_Link* l = Delta_At(s, *mark, stream);
		*mark		    = l->Next;
		if(l->Token >= 0) {
			return &s->Tokens[l->Token];
		}
	}
	return NULL;
}

void Delta_Free(DeltaState* s) {
	arrfree(s->Links);
	arrfree(s->Tokens);
	arrfree(s->Pointers);
	arrfree(s->Seen);
	arrfree(s->Stack);
}
