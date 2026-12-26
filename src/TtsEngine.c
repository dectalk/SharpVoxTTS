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
	int16_t f4p = (int16_t)ClampI((int32_t)(3650 * ts) + lo, 100, 8000);
	int16_t f5p = (int16_t)ClampI((int32_t)(4200 * ts) + lo, 100, 8000);
	int16_t f6p = (int16_t)ClampI((int32_t)(6800 * ts) + lo, 100, 8000);
	Synthesizer_SetVoice(&s->Synth, v->NGain, true,
			     (int16_t)ClampI(v->F4Freq + lo, 100, 8000), v->F4BW,
			     (int16_t)ClampI(v->F5Freq + lo, 100, 8000), v->F5BW,
			     f4p, 150,
			     f5p, 400,
			     f6p, 1000,
			     v->AGain, v->ACycle);
	s->Synth.Jitter		 = v->Jitter;
	s->Synth.Shimmer	 = v->Shimmer;
	s->Synth.Diplophonia	 = v->Diplophonia;
	s->Synth.FryAmount	 = v->FryAmount;
	s->Synth.SubglottalAmt	 = v->SubglottalAmt;
	s->Synth.BreathAmt	 = v->BreathAmt;
	s->Synth.IdentityProfile = v->IdentityProfile;
	s->Synth.TractScale	 = ts;
	s->Synth.BasePitchHz   = v->PitchHz;
	s->Synth.LarynxOffset  = lo;
	s->Synth.PharyngealAmt = v->PharyngealAmt;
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
		    int32_t sampleRate) {
	memset(s, 0, sizeof(*s));
	s->SampleRate = sampleRate;
	s->Voice      = *voice;
	s->Lang	      = Language_English;
	Phonemizer_Init(&s->Fe, dictData, dictSize);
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

void TtsEngine_SetVoice(TtsEngineState* s, const VoiceData* voice) {
	s->Voice = *voice;
	TtsEngine_RebuildPipeline(s);
}

static void TtsEngine_ApplyCommand(TtsEngineState* s, const TextCommands_Command* cmd) {
	switch(cmd->Type) {
		case TextCommands_kRate:
			s->Voice.Rate = (int16_t)ClampI(cmd->Value, 20, 960);
			TtsEngine_ResetAudioProcessor(s);
			KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			break;
		case TextCommands_kPitch:
			s->Voice.PitchHz = (int16_t)ClampI(cmd->Value, 40, 500);
			TtsEngine_ResetAudioProcessor(s);
			s->Synth.BasePitchHz = s->Voice.PitchHz;
			KlattschParser_ResetVoice(&s->Klattsch, &s->Voice);
			break;
		case TextCommands_kVolume:
			s->Voice.VGain = (int16_t)ClampI(cmd->Value, 0, 100);
			Synthesizer_ComputeGlotWave(&s->Synth, (int16_t)s->Voice.VGain);
			break;
		case TextCommands_kEffort:
			s->Fe.BaseEffort = (uint8_t)ClampI(cmd->Value, 1, 100);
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

typedef struct TtsEngine_SpeakCtx {
	TtsEngineState*	  s;
	TtsEngine_ChunkFn onChunk;
	void*		  user;
	int32_t		  sampleOffset;
	// 60 Hz tick counter, kept across clauses so the formant grid and its
	// timestamps stay absolute from the start of the utterance.
	int32_t tickIndex;
	bool	lastSegment;

	// clause being rendered
	int32_t			planEnd;
	TtsEngine_PhonemeEvent* events;
	int32_t*		onsets;
	size_t			cursor;
	TtsEngine_FormantEvent* formantEvents;
	int32_t*		formantSamples;
	size_t			formantCursor;
	int16_t*		chunk;
	int32_t			frameInChunk;
	int32_t			chunkFill; // samples rendered into the current chunk
	int64_t			scaleAcc;  // speed-split remainder, Q12 samples
	bool			stopped;
} TtsEngine_SpeakCtx;

#define TtsEngine_kFramesPerChunk 10
#define TtsEngine_kMinFrameSamples 4 // shortest speed-split frame
#define TtsEngine_kMaxFrameScale 5   // longest speed-split frame, in planned frames (75/20 wpm = 3.75)

// Sample position of a 60 Hz formant tick
static int32_t TtsEngine_TickSample(const TtsEngine_SpeakCtx* c) {
	return (int32_t)(((int64_t)c->tickIndex * c->s->SampleRate + 30) / 60);
}

// make a tone
static bool TtsEngine_EmitTone(TtsEngine_SpeakCtx* c, uint32_t freqHz, uint32_t freq2Hz, uint32_t durationMs) {
	if(durationMs == 0) {
		return true;
	}

	const int32_t rate  = c->s->SampleRate;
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
		ok = c->onChunk(buf, n, NULL, 0, NULL, 0, c->user);
		c->sampleOffset += n;
		done += n;
	}
	free(buf);
	// no formants during a tone, skip its ticks so later events stay in sync
	while(TtsEngine_TickSample(c) < c->sampleOffset) {
		c->tickIndex++;
	}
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

// Sends the first len samples of the chunk with the events that fall inside it
static bool TtsEngine_SendChunk(TtsEngine_SpeakCtx* c, int32_t len) {
	size_t first  = c->cursor;
	size_t fFirst = c->formantCursor;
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
	bool ok = c->onChunk(c->chunk, len, c->events + first, (int32_t)(c->cursor - first),
			     c->formantEvents + fFirst, (int32_t)(c->formantCursor - fFirst), c->user);
	c->sampleOffset += len;
	return ok;
}

// Samples for one frame at its speed-split scale; the remainder carries so the pace stays exact.
static int32_t TtsEngine_FrameSamples(TtsEngine_SpeakCtx* c, const Frame* frame) {
	int32_t scale = frame->TimeScale ? frame->TimeScale : 4096;
	if(frame->Singing) scale = 4096;
	c->scaleAcc += (int64_t)c->s->Synth.BaseFrameLen * scale;
	int32_t n = (int32_t)(c->scaleAcc >> 12);
	c->scaleAcc -= (int64_t)n << 12;
	if(n < TtsEngine_kMinFrameSamples) n = TtsEngine_kMinFrameSamples;
	if(n > c->s->Synth.BaseFrameLen * TtsEngine_kMaxFrameScale) n = c->s->Synth.BaseFrameLen * TtsEngine_kMaxFrameScale;
	return n;
}

static bool TtsEngine_OnFrame(const Frame* frame, void* user) {
	TtsEngine_SpeakCtx* c	     = (TtsEngine_SpeakCtx*)user;
	const int32_t	    frameLen = TtsEngine_FrameSamples(c, frame);
	int32_t		    frameEnd = c->sampleOffset + c->chunkFill + frameLen;
	while(TtsEngine_TickSample(c) < frameEnd) {
		TtsEngine_FormantEvent fe = {c->tickIndex / 60.0f, (float)Frame_PitchToHz(frame->F1),
					     (float)Frame_PitchToHz(frame->F2), (float)Frame_PitchToHz(frame->F3)};
		arrput(c->formantEvents, fe);
		arrput(c->formantSamples, TtsEngine_TickSample(c));
		c->tickIndex++;
	}

	c->s->Synth.SampFrameLen = frameLen;
	Synthesizer_SynthesizeFrame(&c->s->Synth, *frame, c->chunk, c->chunkFill);
	c->s->Synth.SampFrameLen = c->s->Synth.BaseFrameLen;
	c->chunkFill += frameLen;
	if(++c->frameInChunk < TtsEngine_kFramesPerChunk) {
		return true;
	}
	c->stopped = !TtsEngine_SendChunk(c, c->chunkFill);
	memset(c->chunk, 0, (size_t)c->chunkFill * sizeof(int16_t));
	c->frameInChunk = 0;
	c->chunkFill	= 0;
	return !c->stopped;
}

// Renders one clause plan, slicing its events into the chunks they fall in.
static bool TtsEngine_SpeakPlan(TtsEngine_SpeakCtx* c, const ClausePlan* plan, bool wordStarts) {
	TtsEngineState* s = c->s;
	int32_t		frameOff = 0;
	int64_t		sampQ12	 = 0; // planned position in output samples, Q12, following the speed split
	const int32_t	base	 = s->Synth.BaseFrameLen;
	const bool	sung	 = plan->Pitch.Singing != 0;
	for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
		int16_t phon	= plan->PhonBuf[i];
		bool	emitSil = phon == _SIL_ && (i == 0 || plan->PhonBuf[i - 1] != _SIL_);
		if(phon != _SIL_ || emitSil) {
			int32_t		       onset  = c->sampleOffset + (int32_t)(sampQ12 >> 12);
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
		int32_t scale = (!sung && plan->RateScaleBuf) ? plan->RateScaleBuf[i] : 4096;
		sampQ12 += (int64_t)plan->DurBuf[i] * base * scale;
	}
	(void)frameOff;
	c->planEnd	 = c->sampleOffset + (int32_t)(sampQ12 >> 12);
	c->cursor	 = 0;
	c->formantCursor = 0;
	c->frameInChunk	 = 0;
	c->chunkFill	 = 0;
	c->scaleAcc	 = 0;
	c->chunk	 = (int16_t*)calloc((size_t)(TtsEngine_kFramesPerChunk * base * TtsEngine_kMaxFrameScale), sizeof(int16_t));

	SpeechRenderer_RenderStreaming(&s->Renderer, plan, TtsEngine_OnFrame, c);
	bool ok = !c->stopped;
	if(ok && c->frameInChunk > 0) {
		ok = TtsEngine_SendChunk(c, c->chunkFill);
	}
	if(ok && (c->cursor < arrlenu(c->onsets) || c->formantCursor < arrlenu(c->formantSamples))) {
		// plan produced no audio frames; deliver its events with an empty chunk
		ok = c->onChunk(c->chunk, 0, c->events + c->cursor, (int32_t)(arrlenu(c->onsets) - c->cursor),
				c->formantEvents + c->formantCursor,
				(int32_t)(arrlenu(c->formantSamples) - c->formantCursor), c->user);
	}
	free(c->chunk);
	arrfree(c->events);
	arrfree(c->onsets);
	arrfree(c->formantEvents);
	arrfree(c->formantSamples);
	return ok;
}

static bool TtsEngine_SpeakTokens(TtsEngine_SpeakCtx* c, const PhonemeToken* tokens, size_t count, int16_t endPunct, bool wordStarts) {
	ClausePlan plan;
	ClausePlan_Init(&plan);
	AudioProcessor_Process(&c->s->Be, tokens, (int32_t)count, endPunct, &plan);
	bool ok = TtsEngine_SpeakPlan(c, &plan, wordStarts);
	ClausePlan_Free(&plan);
	return ok;
}

static bool TtsEngine_SpeakClause(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user) {
	TtsEngine_SpeakCtx* c = (TtsEngine_SpeakCtx*)user;
	if(endPunct == 0 && c->lastSegment && isLast)
		endPunct = _Period_;
	return TtsEngine_SpeakTokens(c, tokens, count, endPunct, true);
}

bool TtsEngine_Speak(TtsEngineState* s, const char* text, size_t length, TtsEngine_ChunkFn onChunk, void* user) {
	TtsEngine_SpeakCtx c;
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
				ok = TtsEngine_EmitTone(&c, seg->Cmd.ToneArgs[0], seg->Cmd.Value, seg->Cmd.ToneArgs[1]);
			}
			continue;
		}

		if(seg->Kind == TextCommands_kKlattschText) {
			PhonemeToken* tokens = TtsEngine_CompileKlattsch(s, seg);
			if(arrlen(tokens) > 0) {
				ok = TtsEngine_SpeakTokens(&c, tokens, arrlenu(tokens), 0, false);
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
		ok	      = Phonemizer_TextToSentenceTokens(&s->Fe, seg->Text, arrlenu(seg->Text), TtsEngine_SpeakClause, &c);
	}
	TextCommands_FreeSegments(segments);
	if(!ok) {
		// cut off mid sound, clear it so it does not leak into next call
		TtsEngine_RebuildPipeline(s);
	}
	return ok;
}
