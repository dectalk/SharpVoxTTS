#include "../include/TtsEngine.h"
#include "../include/Frame.h"
#include "../include/PitchInterpolator.h"
#include "../include/TextCommands.h"
#include "../include/VoicePresets.h"
#include "../include/stb_ds.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int32_t TtsEngine_Clamp(int32_t v, int32_t lo, int32_t hi) {
	return v < lo ? lo : v > hi ? hi
				    : v;
}

// Resets renderer and synth to a fresh state for the current voice without
// touching AudioProcessor clause-transition state.
static void TtsEngine_ResetSynthVoice(TtsEngineState* s) {
	SpeechRenderer_Init(&s->Renderer, &s->Voice);
	Synthesizer_Free(&s->Synth);
	Synthesizer_Init(&s->Synth, s->SampleRate);
	const VoiceData* v  = &s->Voice;
	int16_t		 lo = v->LarynxOffset;
	// Parallel frication bank: baseline formants scaled by TractScale (small
	// tract -> higher frication). Not voice-tunable; user control was retired
	// since it harms intelligibility. F6pBW=1000 is the wide anti-whistle shelf.
	float	ts  = v->TractScale > 0 ? v->TractScale : 1.0f;
	int16_t f4p = (int16_t)TtsEngine_Clamp((int32_t)(3650 * ts) + lo, 100, 8000);
	int16_t f5p = (int16_t)TtsEngine_Clamp((int32_t)(4200 * ts) + lo, 100, 8000);
	int16_t f6p = (int16_t)TtsEngine_Clamp((int32_t)(6800 * ts) + lo, 100, 8000);
	Synthesizer_SetVoice(&s->Synth, v->NGain, true,
			     (int16_t)TtsEngine_Clamp(v->F4Freq + lo, 100, 8000), v->F4BW,
			     (int16_t)TtsEngine_Clamp(v->F5Freq + lo, 100, 8000), v->F5BW,
			     f4p, 150,
			     f5p, 400,
			     f6p, 1000,
			     v->NasalBase, v->NasalBW,
			     v->AGain, v->ACycle);
	s->Synth.Jitter		 = v->Jitter;
	s->Synth.Shimmer	 = v->Shimmer;
	s->Synth.Diplophonia	 = v->Diplophonia;
	s->Synth.FryAmount	 = v->FryAmount;
	s->Synth.SubglottalAmt	 = v->SubglottalAmt;
	s->Synth.BreathAmt	 = v->BreathAmt;
	s->Synth.IdentityProfile = v->IdentityProfile;
	Synthesizer_OpenQuotient_set(&s->Synth, v->OpenQuotient);
	s->Synth.OQStressLink  = v->OQStressLink;
	s->Synth.OQF0Link      = v->OQF0Link;
	s->Synth.BasePitchHz   = v->PitchHz;
	s->Synth.LarynxOffset  = lo;
	s->Synth.PharyngealAmt = v->PharyngealAmt;
	s->Synth.PitchOffsetHz = v->PitchOffsetHz;
	s->Synth.LipRounding   = v->LipRounding;
	Synthesizer_ComputeGlotWave(&s->Synth, (int16_t)v->VGain);
}

static void TtsEngine_ResetAudioProcessor(TtsEngineState* s) {
	AudioProcessor_Free(&s->Be);
	AudioProcessor_Init(&s->Be, &s->Voice);
}

static void TtsEngine_RebuildPipeline(TtsEngineState* s) {
	TtsEngine_ResetAudioProcessor(s);
	TtsEngine_ResetSynthVoice(s);
}

void TtsEngine_Init(TtsEngineState* s, const VoiceData* voice, const uint8_t* dictData, size_t dictSize,
		    Phonemizer_SymbolFn symbols, int32_t sampleRate) {
	memset(s, 0, sizeof(*s));
	s->SampleRate = sampleRate;
	s->Voice      = *voice;
	s->Lang	      = Language_English;
	Phonemizer_Init(&s->Fe, dictData, dictSize, symbols);
	AudioProcessor_Init(&s->Be, voice);
	Synthesizer_Init(&s->Synth, sampleRate);
	SpeechRenderer_Init(&s->Renderer, voice);
	KlattschParser_Init(&s->Klattsch);
	TtsEngine_RebuildPipeline(s);
}

void TtsEngine_Free(TtsEngineState* s) {
	AudioProcessor_Free(&s->Be);
	Synthesizer_Free(&s->Synth);
}

void TtsEngine_Copy(TtsEngineState* dst, const TtsEngineState* src) {
	*dst = *src;
	AudioProcessor_Copy(&dst->Be, &src->Be);
	Synthesizer_Copy(&dst->Synth, &src->Synth);
}

void TtsEngine_SetVoice(TtsEngineState* s, const VoiceData* voice) {
	s->Voice = *voice;
	TtsEngine_RebuildPipeline(s);
}

void TtsEngine_ApplyVoice(TtsEngineState* s) {
	TtsEngine_RebuildPipeline(s);
}

static void TtsEngine_ApplyCommand(TtsEngineState* s, const TextCommands_Command* cmd) {
	switch(cmd->Type) {
		case TextCommands_kRate:
			s->Voice.Rate = (int16_t)TtsEngine_Clamp(cmd->Value, 40, 600);
			TtsEngine_ResetAudioProcessor(s);
			KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			break;
		case TextCommands_kPitch:
			s->Voice.PitchHz = (int16_t)TtsEngine_Clamp(cmd->Value, 40, 500);
			TtsEngine_ResetAudioProcessor(s);
			s->Synth.BasePitchHz = s->Voice.PitchHz;
			KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			break;
		case TextCommands_kVolume:
			s->Voice.VGain = (int16_t)TtsEngine_Clamp(cmd->Value, 0, 100);
			Synthesizer_ComputeGlotWave(&s->Synth, (int16_t)s->Voice.VGain);
			break;
		case TextCommands_kEffort:
			s->Fe.BaseEffort = (uint8_t)TtsEngine_Clamp(cmd->Value, 1, 100);
			break;
		case TextCommands_kVoice:
			if(VoicePresets_TryGet(cmd->VoiceName, &s->Voice)) {
				TtsEngine_RebuildPipeline(s);
				KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			}
			break;
		case TextCommands_kTone:
			break;
		case TextCommands_kLanguage:
			s->Lang	   = (Language)cmd->Value;
			s->Fe.Lang = s->Lang;
			break;
		case TextCommands_kCustom:
		{
			bool changed = false;
			for(size_t k = 0; k < arrlenu(cmd->Params); k++)
				changed |= VoicePresets_SetParam(&s->Voice, cmd->Params[k].Name, cmd->Params[k].Value);
			if(changed) {
				TtsEngine_RebuildPipeline(s);
				KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			}
			break;
		}
	}
}

// make a tone
static bool TtsEngine_EmitTone(TtsEngineState* s, uint32_t freqHz, uint32_t freq2Hz, uint32_t durationMs,
			       TtsEngine_BufferFn onBuffer, void* user) {
	if(durationMs == 0) {
		return true;
	}

	const int32_t rate  = s->SampleRate;
	int64_t	      freq  = (int64_t)freqHz < (int64_t)rate * 9 / 20 ? (int64_t)freqHz : (int64_t)rate * 9 / 20;
	int64_t	      total = ((int64_t)durationMs * rate) / 1000;
	if(total < 1) {
		return true;
	}

	const double kAmplitude = 8192.0;
	const double kTwoPi	= 6.28318530717958647692;

	int64_t fade	 = total / 2 < (int64_t)rate / 200 ? total / 2 : (int64_t)rate / 200;
	int64_t chunk	 = (int64_t)rate / 50 > 1 ? (int64_t)rate / 50 : 1; // 20 ms
	double	phase	 = 0.0;
	double	phaseInc = kTwoPi * (double)freq / (double)rate;

	int16_t* buf = (int16_t*)malloc((size_t)chunk * sizeof(int16_t));
	bool	 ok  = true;
	for(int64_t done = 0; ok && done < total;) {
		int32_t n = (int32_t)(chunk < total - done ? chunk : total - done);
		for(int32_t k = 0; k < n; k++) {
			int64_t idx  = done + k;
			double	gain = 1.0;
			if(fade > 0) {
				int64_t tail = total - 1 - idx;
				if(idx < fade) {
					gain = (double)idx / (double)fade;
				}
				if(tail < fade) {
					double g = (double)tail / (double)fade;
					gain	 = g < gain ? g : gain;
				}
			}
			buf[k] = (int16_t)lround(kAmplitude * gain * (sin(phase) + sin(kTwoPi * freq2Hz * idx / rate)));
			phase += phaseInc;
			if(phase >= kTwoPi) {
				phase -= kTwoPi;
			}
		}
		ok = onBuffer(buf, n, user);
		done += n;
	}
	free(buf);
	return ok;
}

typedef void (*TtsEngine_FrameFn)(int32_t frameIndex, const Frame* frame, void* user);

typedef struct TtsEngine_RenderCtx {
	TtsEngineState*	   s;
	TtsEngine_BufferFn onBuffer;
	TtsEngine_FrameFn  onFrame;
	void*		   user;
	int16_t*	   chunk;
	int32_t		   chunkLen;
	int32_t		   frameInChunk;
	int32_t		   frameIndex;
	bool		   stopped;
} TtsEngine_RenderCtx;

static bool TtsEngine_OnRendered(const Frame* frame, void* user) {
	TtsEngine_RenderCtx* c = (TtsEngine_RenderCtx*)user;
	if(c->onFrame) {
		c->onFrame(c->frameIndex, frame, c->user);
	}
	Synthesizer_SynthesizeFrame(&c->s->Synth, *frame, c->chunk, c->frameInChunk * c->s->Synth.SampFrameLen);
	c->frameInChunk++;
	c->frameIndex++;

	if(c->frameInChunk >= 10) {
		if(!c->onBuffer(c->chunk, c->chunkLen, c->user)) {
			c->stopped = true;
			return false;
		}
		memset(c->chunk, 0, (size_t)c->chunkLen * sizeof(int16_t));
		c->frameInChunk = 0;
	}
	return true;
}

static bool TtsEngine_RenderPlan(TtsEngineState* s, const ClausePlan* plan, TtsEngine_BufferFn onBuffer,
				 TtsEngine_FrameFn onFrame, void* user) {
	const int32_t	    framesPerChunk = 10;
	TtsEngine_RenderCtx c;
	memset(&c, 0, sizeof(c));
	c.s	   = s;
	c.onBuffer = onBuffer;
	c.onFrame  = onFrame;
	c.user	   = user;
	c.chunkLen = framesPerChunk * s->Synth.SampFrameLen;
	c.chunk	   = (int16_t*)calloc((size_t)c.chunkLen, sizeof(int16_t));

	SpeechRenderer_RenderStreaming(&s->Renderer, plan, TtsEngine_OnRendered, &c);

	bool ok = !c.stopped;
	if(ok && c.frameInChunk > 0) {
		ok = onBuffer(c.chunk, c.frameInChunk * s->Synth.SampFrameLen, user);
	}
	free(c.chunk);
	return ok;
}

static bool TtsEngine_RenderTokens(TtsEngineState* s, const PhonemeToken* tokens, size_t count, int16_t endPunct,
				   TtsEngine_BufferFn onBuffer, void* user) {
	ClausePlan plan;
	ClausePlan_Init(&plan);
	AudioProcessor_Process(&s->Be, tokens, (int32_t)count, endPunct, &plan);
	bool ok = TtsEngine_RenderPlan(s, &plan, onBuffer, NULL, user);
	ClausePlan_Free(&plan);
	return ok;
}

static PhonemeToken* TtsEngine_CompileKlattsch(TtsEngineState* s, const TextCommands_Segment* seg) {
	KlattschParser_Token* toks  = KlattschParser_Tokenize(seg->Text, arrlenu(seg->Text));
	PhonemeToken*	      phons = KlattschParser_CompileToTokens(&s->Klattsch, toks, arrlenu(toks));
	arrfree(toks);
	return phons;
}

// Index of the last segment that is not a command, or the count when there is none
static size_t TtsEngine_LastContent(const TextCommands_Segment* segments) {
	size_t n = arrlenu(segments);
	for(size_t i = n; i-- > 0;)
		if(segments[i].Kind != TextCommands_kCmd) {
			return i;
		}
	return n;
}

typedef struct TtsEngine_NameCtx {
	char* out;
} TtsEngine_NameCtx;

static bool TtsEngine_CollectNames(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user) {
	(void)endPunct;
	(void)isLast;
	TtsEngine_NameCtx* c = (TtsEngine_NameCtx*)user;
	for(size_t i = 0; i < count; i++) {
		const char* name = KlattschParser_PhonemeName(tokens[i].Phon);
		if(tokens[i].Phon == _SIL_ || name == NULL) {
			continue;
		}
		for(; *name; name++) {
			arrput(c->out, (char)tolower((unsigned char)*name));
		}
		arrput(c->out, 0);
	}
	return true;
}

char* TtsEngine_PhonemizeWord(TtsEngineState* s, const char* word, size_t length) {
	TtsEngine_NameCtx     c		= {NULL};
	const Language	      savedLang = s->Lang;
	TextCommands_Segment* segments	= TextCommands_ParseSegments(word, length, &s->Klattsch);
	for(size_t si = 0; si < arrlenu(segments); si++) {
		const TextCommands_Segment* seg = &segments[si];
		if(seg->Kind == TextCommands_kCmd) {
			if(seg->Cmd.Type == TextCommands_kLanguage) {
				TtsEngine_ApplyCommand(s, &seg->Cmd);
			}
			continue;
		}
		if(seg->Kind == TextCommands_kKlattschText || seg->Kind == TextCommands_kSinging) {
			continue;
		}
		Phonemizer_TextToSentenceTokens(&s->Fe, seg->Text, arrlenu(seg->Text), TtsEngine_CollectNames, &c);
	}
	TextCommands_FreeSegments(segments);
	s->Lang	   = savedLang;
	s->Fe.Lang = savedLang;
	return c.out;
}

// Walks a plan frame by frame through PitchInterpolator and appends one diagnostic record per frame.
static void TtsEngine_AppendPitchFrameRecords(const ClausePlan* plan, TtsEngine_PitchFrameRecord** records) {
	PitchInterpolatorState pi;
	PitchInterpolator_Init(&pi, plan);
	int32_t phonIdx = 0, frameInPhon = 0;
	int32_t totalFrames = 0;
	for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
		totalFrames += plan->DurBuf[i];
	}
	for(int32_t f = 0; f < totalFrames; f++) {
		if(frameInPhon == 0) {
			PitchInterpolator_DoNote(&pi, phonIdx);
		}
		PitchInterpolator_Step(&pi);
		const char*		   namePtr = AudioProcessor_PhonemeNamesTable[plan->PhonBuf[phonIdx]];
		TtsEngine_PitchFrameRecord rec	   = {namePtr ? namePtr : "?", frameInPhon, PitchInterpolator_DbgF0(&pi),
						      PitchInterpolator_DbgFujiExcursion(&pi), PitchInterpolator_DbgPhraseResp(&pi),
						      PitchInterpolator_DbgAccentResp(&pi), PitchInterpolator_DbgBaselineOffset(&pi),
						      PitchInterpolator_DbgTotalOffset(&pi)};
		arrput(*records, rec);
		frameInPhon++;
		if(frameInPhon >= plan->DurBuf[phonIdx]) {
			phonIdx++;
			frameInPhon = 0;
		}
	}
	PitchInterpolator_Free(&pi);
}

typedef struct TtsEngine_FirstCtx {
	PhonemeToken* tokens;
	int16_t	      endPunct;
	bool	      got;
} TtsEngine_FirstCtx;

// Just take the first sentence for now if multi-sentence
static bool TtsEngine_TakeFirst(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user) {
	(void)isLast;
	TtsEngine_FirstCtx* c = (TtsEngine_FirstCtx*)user;
	if(c->got) {
		return true;
	}
	for(size_t i = 0; i < count; i++) {
		arrput(c->tokens, tokens[i]);
	}
	c->endPunct = endPunct;
	c->got	    = true;
	return true;
}

TtsEngine_PitchFrameRecord* TtsEngine_DumpPitchFrames(TtsEngineState* s, const char* text, size_t length) {
	TtsEngine_PitchFrameRecord* records  = NULL;
	TextCommands_Segment*	    segments = TextCommands_ParseSegments(text, length, &s->Klattsch);
	for(size_t si = 0; si < arrlenu(segments); si++) {
		const TextCommands_Segment* seg = &segments[si];
		if(seg->Kind == TextCommands_kCmd) {
			continue;
		}

		PhonemeToken* tokens   = NULL;
		int16_t	      endPunct = 0;
		ClausePlan    plan;
		ClausePlan_Init(&plan);

		if(seg->Kind == TextCommands_kKlattschText) {
			tokens = TtsEngine_CompileKlattsch(s, seg);
		} else if(seg->Kind == TextCommands_kSinging) {
			AudioProcessor_ProcessSinging(&s->Be, seg->Singing, (int32_t)arrlen(seg->Singing), &plan);
			TtsEngine_AppendPitchFrameRecords(&plan, &records);
			ClausePlan_Free(&plan);
			continue;
		} else {
			TtsEngine_FirstCtx first = {NULL, 0, false};
			Phonemizer_TextToSentenceTokens(&s->Fe, seg->Text, arrlenu(seg->Text), TtsEngine_TakeFirst, &first);
			tokens	 = first.tokens;
			endPunct = first.endPunct;
			if(arrlen(tokens) == 0) {
				arrfree(tokens);
				ClausePlan_Free(&plan);
				continue;
			}
		}

		AudioProcessor_Process(&s->Be, tokens, (int32_t)arrlen(tokens), endPunct, &plan);
		TtsEngine_AppendPitchFrameRecords(&plan, &records);
		ClausePlan_Free(&plan);
		arrfree(tokens);
	}
	TextCommands_FreeSegments(segments);
	return records;
}

typedef struct TtsEngine_SpeakCtx {
	TtsEngineState*	   s;
	TtsEngine_BufferFn onBuffer;
	void*		   user;
	bool		   lastSegment;
} TtsEngine_SpeakCtx;

static bool TtsEngine_SpeakClause(const PhonemeToken* tokens, size_t count, int16_t ep, bool isLast, void* user) {
	TtsEngine_SpeakCtx* c = (TtsEngine_SpeakCtx*)user;
	if(ep == 0 && c->lastSegment && isLast)
		ep = _Period_;
	return TtsEngine_RenderTokens(c->s, tokens, count, ep, c->onBuffer, c->user);
}

bool TtsEngine_Speak(TtsEngineState* s, const char* text, size_t length, TtsEngine_BufferFn onBuffer, void* user) {
	KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
	TextCommands_Segment* segments	  = TextCommands_ParseSegments(text, length, &s->Klattsch);
	size_t		      lastContent = TtsEngine_LastContent(segments);
	bool		      ok	  = true;
	for(size_t si = 0; ok && si < arrlenu(segments); si++) {
		const TextCommands_Segment* seg = &segments[si];
		if(seg->Kind == TextCommands_kCmd) {
			TtsEngine_ApplyCommand(s, &seg->Cmd);
			if(seg->Cmd.Type == TextCommands_kTone) {
				ok = TtsEngine_EmitTone(s, seg->Cmd.ToneArgs[0], seg->Cmd.Value, seg->Cmd.ToneArgs[1], onBuffer, user);
			}
			continue;
		}
		if(seg->Kind == TextCommands_kKlattschText) {
			PhonemeToken* tokens = TtsEngine_CompileKlattsch(s, seg);
			if(arrlen(tokens) > 0) {
				ok = TtsEngine_RenderTokens(s, tokens, arrlenu(tokens), 0, onBuffer, user);
			}
			arrfree(tokens);
			continue;
		}
		if(seg->Kind == TextCommands_kSinging) {
			ClausePlan plan;
			ClausePlan_Init(&plan);
			AudioProcessor_ProcessSinging(&s->Be, seg->Singing, (int32_t)arrlen(seg->Singing), &plan);
			ok = TtsEngine_RenderPlan(s, &plan, onBuffer, NULL, user);
			ClausePlan_Free(&plan);
			continue;
		}
		TtsEngine_SpeakCtx c = {s, onBuffer, user, si == lastContent};
		ok		     = Phonemizer_TextToSentenceTokens(&s->Fe, seg->Text, arrlenu(seg->Text), TtsEngine_SpeakClause, &c);
	}
	TextCommands_FreeSegments(segments);
	return ok;
}

typedef struct TtsEngine_EventCtx {
	TtsEngineState*	  s;
	TtsEngine_ChunkFn onChunk;
	void*		  user;
	int32_t		  sampleOffset;
	bool		  rendered;
	// 60 Hz tick counter, kept across clauses so the formant grid and its
	// timestamps stay absolute from the start of the utterance.
	int32_t tickIndex;
	bool	lastSegment;

	// clause being rendered
	int32_t			clauseStart;
	int32_t			planEnd;
	TtsEngine_PhonemeEvent* events;
	int32_t*		onsets;
	size_t			cursor;
	TtsEngine_FormantEvent* formantEvents;
	int32_t*		formantSamples;
	size_t			formantCursor;
} TtsEngine_EventCtx;

static bool TtsEngine_EventChunk(const int16_t* buf, int32_t len, void* user) {
	TtsEngine_EventCtx* c	   = (TtsEngine_EventCtx*)user;
	size_t		    first  = c->cursor;
	size_t		    fFirst = c->formantCursor;
	// zero-duration tail events sit exactly on planEnd; flush with the final chunk
	int32_t limit = c->sampleOffset + len;
	if(limit >= c->planEnd) {
		limit = c->planEnd + 1;
	}
	while(c->cursor < arrlenu(c->onsets) && c->onsets[c->cursor] < limit) {
		c->cursor++;
	}
	while(c->formantCursor < arrlenu(c->formantSamples) && c->formantSamples[c->formantCursor] < limit) {
		c->formantCursor++;
	}
	bool ok = c->onChunk(buf, len, c->events + first, (int32_t)(c->cursor - first),
			     c->formantEvents + fFirst, (int32_t)(c->formantCursor - fFirst), c->user);
	c->sampleOffset += len;
	return ok;
}

// emit the formant events
static void TtsEngine_EventFrame(int32_t frameIndex, const Frame* frame, void* user) {
	TtsEngine_EventCtx* c	       = (TtsEngine_EventCtx*)user;
	int32_t		    frameStart = c->clauseStart + frameIndex * c->s->Synth.SampFrameLen;
	int32_t		    frameEnd   = frameStart + c->s->Synth.SampFrameLen;
	float		    f1	       = (float)Frame_PitchToHz(frame->F1);
	float		    f2	       = (float)Frame_PitchToHz(frame->F2);
	float		    f3	       = (float)Frame_PitchToHz(frame->F3);
	while(true) {
		int32_t tickSample = (int32_t)(((int64_t)c->tickIndex * c->s->SampleRate + 30) / 60);
		if(tickSample >= frameEnd) {
			break;
		}
		TtsEngine_FormantEvent fe = {c->tickIndex / 60.0f, f1, f2, f3};
		arrput(c->formantEvents, fe);
		arrput(c->formantSamples, tickSample);
		c->tickIndex++;
	}
}

// Renders one clause plan, slicing its events into the chunks they fall in.
static bool TtsEngine_SpeakPlan(TtsEngine_EventCtx* c, const ClausePlan* plan, bool wordStarts) {
	TtsEngineState* s = c->s;
	c->clauseStart	  = c->sampleOffset;
	int32_t frameOff  = 0;
	for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
		int16_t phon	= plan->PhonBuf[i];
		bool	emitSil = phon == _SIL_ && (i == 0 || plan->PhonBuf[i - 1] != _SIL_);
		if(phon != _SIL_ || emitSil) {
			int32_t		       onset  = c->sampleOffset + frameOff * s->Synth.SampFrameLen;
			bool		       ws     = wordStarts && phon != _SIL_ &&
							(plan->PhonCtrlBuf[i] & kWord_Start) != 0;
			int64_t		       ctl    = plan->PhonCtrlBuf[i];
			uint8_t		       stress = (ctl & kPrimOrEmphStress) != 0 ? 1 : (ctl & kSecondaryStress) != 0 ? 2
															   : 0;
			TtsEngine_PhonemeEvent ev     = {phon, (float)onset / s->SampleRate, ws, stress};
			arrput(c->events, ev);
			arrput(c->onsets, onset);
		}
		frameOff += plan->DurBuf[i];
	}
	c->planEnd	 = c->sampleOffset + frameOff * s->Synth.SampFrameLen;
	c->cursor	 = 0;
	c->formantCursor = 0;

	// Fresh renderer/synth per clause, matching the previous batched behavior.
	TtsEngine_ResetSynthVoice(s);
	c->rendered = true;
	bool ok	    = TtsEngine_RenderPlan(s, plan, TtsEngine_EventChunk, TtsEngine_EventFrame, c);
	if(ok && (c->cursor < arrlenu(c->onsets) || c->formantCursor < arrlenu(c->formantSamples))) {
		// plan produced no audio frames; deliver its events with an empty chunk
		static const int16_t kEmpty = 0;
		ok			    = c->onChunk(&kEmpty, 0, c->events + c->cursor, (int32_t)(arrlenu(c->onsets) - c->cursor),
							 c->formantEvents + c->formantCursor,
							 (int32_t)(arrlenu(c->formantSamples) - c->formantCursor), c->user);
	}
	arrfree(c->events);
	arrfree(c->onsets);
	arrfree(c->formantEvents);
	arrfree(c->formantSamples);
	return ok;
}

static bool TtsEngine_SpeakPlanTokens(TtsEngine_EventCtx* c, const PhonemeToken* tokens, size_t count, int16_t endPunct, bool wordStarts) {
	ClausePlan plan;
	ClausePlan_Init(&plan);
	AudioProcessor_Process(&c->s->Be, tokens, (int32_t)count, endPunct, &plan);
	bool ok = TtsEngine_SpeakPlan(c, &plan, wordStarts);
	ClausePlan_Free(&plan);
	return ok;
}

static bool TtsEngine_EventClause(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user) {
	TtsEngine_EventCtx* c = (TtsEngine_EventCtx*)user;
	if(endPunct == 0 && c->lastSegment && isLast)
		endPunct = _Period_;
	return TtsEngine_SpeakPlanTokens(c, tokens, count, endPunct, true);
}

static bool TtsEngine_ToneChunk(const int16_t* buf, int32_t len, void* user) {
	TtsEngine_EventCtx* c  = (TtsEngine_EventCtx*)user;
	bool		    ok = c->onChunk(buf, len, NULL, 0, NULL, 0, c->user);
	c->sampleOffset += len;
	return ok;
}

bool TtsEngine_SpeakWithEvents(TtsEngineState* s, const char* text, size_t length, TtsEngine_ChunkFn onChunk, void* user) {
	TtsEngine_EventCtx c;
	memset(&c, 0, sizeof(c));
	c.s	  = s;
	c.onChunk = onChunk;
	c.user	  = user;

	KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
	TextCommands_Segment* segments	  = TextCommands_ParseSegments(text, length, &s->Klattsch);
	size_t		      lastContent = TtsEngine_LastContent(segments);
	bool		      ok	  = true;
	for(size_t si = 0; ok && si < arrlenu(segments); si++) {
		const TextCommands_Segment* seg = &segments[si];
		if(seg->Kind == TextCommands_kCmd) {
			TtsEngine_ApplyCommand(s, &seg->Cmd);
			if(seg->Cmd.Type == TextCommands_kTone) {
				ok = TtsEngine_EmitTone(s, seg->Cmd.ToneArgs[0], seg->Cmd.Value, seg->Cmd.ToneArgs[1], TtsEngine_ToneChunk, &c);
				// increment the timer so tone doesnt desync events
				while(ok) {
					int32_t tickSample = (int32_t)(((int64_t)c.tickIndex * s->SampleRate + 30) / 60);
					if(tickSample >= c.sampleOffset) {
						break;
					}
					c.tickIndex++;
				}
			}
			continue;
		}

		if(seg->Kind == TextCommands_kKlattschText) {
			PhonemeToken* tokens = TtsEngine_CompileKlattsch(s, seg);
			if(arrlen(tokens) > 0) {
				ok = TtsEngine_SpeakPlanTokens(&c, tokens, arrlenu(tokens), 0, false);
			}
			arrfree(tokens);
			continue;
		}

		if(seg->Kind == TextCommands_kSinging) {
			ClausePlan plan;
			ClausePlan_Init(&plan);
			AudioProcessor_ProcessSinging(&s->Be, seg->Singing, (int32_t)arrlen(seg->Singing), &plan);
			ok = TtsEngine_SpeakPlan(&c, &plan, false);
			ClausePlan_Free(&plan);
			continue;
		}

		c.lastSegment = si == lastContent;
		ok	      = Phonemizer_TextToSentenceTokens(&s->Fe, seg->Text, arrlenu(seg->Text), TtsEngine_EventClause, &c);
	}
	TextCommands_FreeSegments(segments);

	// the batched path left a fresh AudioProcessor behind; keep that post-state
	if(ok && c.rendered) {
		TtsEngine_ResetAudioProcessor(s);
	}
	return ok;
}
