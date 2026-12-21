#include "../include/TempCppTools.hpp"
#include "../include/TtsEngine.hpp"
#include "../include/AudioProcessor.h"
#include "../include/SpeechRenderer.h"
#include "../include/KlattschParser.h"
#include "../include/TextCommands.h"
#include "../include/Phonemizer.hpp"
#include "../include/VoiceData.h"
#include "../include/SynthData.h"
#include "../include/PitchInterpolator.h"
#include "../include/VoicePresets.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>

namespace {
	template <class T>
	T clamp11(T v, T lo, T hi) {
		return v < lo ? lo : v > hi ? hi
					    : v;
	}
} // namespace

namespace KonTalk {

	TtsEngine::TtsEngine(const uint8_t* dictData, size_t dictSize,
			     std::function<const uint8_t*(const std::string&, size_t&)> symbolsTable,
			     int32_t							sampleRate)
	    : TtsEngine(TempCppTools_BaselineVoice(), dictData, dictSize, std::move(symbolsTable), sampleRate) {}

	TtsEngine::TtsEngine(VoiceData	    voice,
			     const uint8_t* dictData, size_t dictSize,
			     std::function<const uint8_t*(const std::string&, size_t&)> symbolsTable,
			     int32_t							sampleRate)
	    : SampleRate(sampleRate),
	      _fe(dictData, dictSize, std::move(symbolsTable)),
	      _voice(voice),
	      _be(voice),
	      _synth(sampleRate) {
		SpeechRenderer_Init(&_renderer, &voice);
		KlattschParser_Init(&_klattsch);
		RebuildPipeline();
	}

	std::vector<std::string> TtsEngine::PhonemizeWord(const std::string& word) {
		std::vector<std::string> result;
		const Language		 savedLang = _language;
		for(const auto& seg : TempCppTools_Segments(word, &_klattsch)) {
			if(seg.Kind == TextCommands_kCmd) {
				if(seg.Cmd.Type == TextCommands_kLanguage) {
					ApplyCommand(seg.Cmd);
				}
				continue;
			}
			if(seg.Kind == TextCommands_kKlattschText || seg.Kind == TextCommands_kSinging) {
				continue;
			}
			_fe.TextToSentenceTokens(TempCppTools_SegText(seg), [&](const std::vector<PhonemeToken>& tokens, int16_t, bool) {
				for(const auto& tok : tokens) {
					const char* name = KlattschParser_PhonemeName(tok.Phon);
					if(tok.Phon == _SIL_ || name == NULL) {
						continue;
					}
					std::string nameStr = name;
					for(char& c : nameStr) {
						c = (char)std::tolower((unsigned char)c);
					}
					result.push_back(nameStr);
				}
			});
		}
		_language = savedLang;
		_fe.Lang  = savedLang;
		return result;
	}

	// Walks a plan frame by frame through PitchInterpolator and appends one diagnostic record per frame.
	static void AppendPitchFrameRecords(const ClausePlan&			      plan,
					    std::vector<TtsEngine::PitchFrameRecord>& records) {
		PitchInterpolatorState pi;
		PitchInterpolator_Init(&pi, &plan);
		int32_t		  phonIdx = 0, frameInPhon = 0;
		int32_t		  totalFrames = 0;
		for(int32_t i = 0; i < plan.PhonBufInIndex; i++) {
			totalFrames += plan.DurBuf[i];
		}
		for(int32_t f = 0; f < totalFrames; f++) {
			if(frameInPhon == 0) {
				PitchInterpolator_DoNote(&pi, phonIdx);
			}
			PitchInterpolator_Step(&pi);
			const char* namePtr = AudioProcessor_PhonemeNamesTable[plan.PhonBuf[phonIdx]];
			records.emplace_back(namePtr ? std::string(namePtr) : std::string("?"),
					     frameInPhon, PitchInterpolator_DbgF0(&pi), PitchInterpolator_DbgFujiExcursion(&pi), PitchInterpolator_DbgPhraseResp(&pi),
					     PitchInterpolator_DbgAccentResp(&pi), PitchInterpolator_DbgBaselineOffset(&pi), PitchInterpolator_DbgTotalOffset(&pi));
			frameInPhon++;
			if(frameInPhon >= plan.DurBuf[phonIdx]) {
				phonIdx++;
				frameInPhon = 0;
			}
		}
		PitchInterpolator_Free(&pi);
	}

	// Returns one record per synthesis frame (5 ms each) with pitch and tilt diagnostics.
	std::vector<TtsEngine::PitchFrameRecord> TtsEngine::DumpPitchFrames(const std::string& text) {
		std::vector<PitchFrameRecord> records;
		for(const auto& seg : TempCppTools_Segments(text, &_klattsch)) {
			if(seg.Kind == TextCommands_kCmd) {
				continue;
			}

			std::vector<PhonemeToken> tokens;
			int16_t			  endPunct = 0;

			if(seg.Kind == TextCommands_kKlattschText) {
				tokens = TempCppTools_CompileKlattsch(&_klattsch, TempCppTools_SegText(seg));
			} else if(seg.Kind == TextCommands_kSinging) {
				TempCppTools_ClausePlan plan;
				AudioProcessor_ProcessSinging(&_be.s, seg.Singing, (int32_t)arrlen(seg.Singing), &plan.p);
				AppendPitchFrameRecords(plan.p, records);
				continue;
			} else {
				// Just take the first sentence for now if multi-sentence
				bool gotFirst = false;
				_fe.TextToSentenceTokens(TempCppTools_SegText(seg),
							 [&](const std::vector<PhonemeToken>& toks, int16_t ep, bool) {
								 if(gotFirst) {
									 return;
								 }
								 tokens	  = toks;
								 endPunct = ep;
								 gotFirst = true;
							 });
				if(tokens.empty()) {
					continue;
				}
			}

			TempCppTools_ClausePlan plan;
			AudioProcessor_Process(&_be.s, tokens.data(), (int32_t)tokens.size(), endPunct, &plan.p);
			AppendPitchFrameRecords(plan.p, records);
		}
		return records;
	}

	void TtsEngine::Speak(const std::string& text,
			      void (*onBuffer)(const int16_t*, int32_t, void*),
			      void* userdata) {
		auto cb = [onBuffer, userdata](const int16_t* buf, int32_t len) {
			onBuffer(buf, len, userdata);
		};
		KlattschParser_ResetVoice(&_klattsch, &_voice);
		TempCppTools_Segments segments(text, &_klattsch);
		size_t lastContent = segments.size();
		for(size_t i = segments.size(); i-- > 0;)
			if(segments[i].Kind != TextCommands_kCmd) {
				lastContent = i;
				break;
			}
		for(size_t si = 0; si < segments.size(); si++) {
			const auto& seg = segments[si];
			if(seg.Kind == TextCommands_kCmd) {
				ApplyCommand(seg.Cmd);
				if(seg.Cmd.Type == TextCommands_kTone) {
					EmitTone(seg.Cmd.ToneArgs[0], seg.Cmd.Value, seg.Cmd.ToneArgs[1], cb);
				}
				continue;
			}
			if(seg.Kind == TextCommands_kKlattschText) {
				auto tokens = TempCppTools_CompileKlattsch(&_klattsch, TempCppTools_SegText(seg));
				if(!tokens.empty()) {
					ProcessSentenceStreaming(tokens, 0, cb);
				}
				continue;
			}
			if(seg.Kind == TextCommands_kSinging) {
				TempCppTools_ClausePlan plan;
				AudioProcessor_ProcessSinging(&_be.s, seg.Singing, (int32_t)arrlen(seg.Singing), &plan.p);
				ProcessSentenceStreamingFromPlan(plan.p, cb);
				continue;
			}
			_fe.TextToSentenceTokens(TempCppTools_SegText(seg),
						 [&](const std::vector<PhonemeToken>& tokens, int16_t ep, bool isLast) {
							 if(ep == 0 && si == lastContent && isLast)
								 ep = _Period_;
							 ProcessSentenceStreaming(tokens, ep, cb);
						 });
		}
	}

	void TtsEngine::ProcessSentenceStreaming(const std::vector<PhonemeToken>& tokens, int16_t endPunct,
						 std::function<void(const int16_t*, int32_t)> onBuffer) {
		TempCppTools_ClausePlan plan;
		AudioProcessor_Process(&_be.s, tokens.data(), (int32_t)tokens.size(), endPunct, &plan.p);
		ProcessSentenceStreamingFromPlan(plan.p, onBuffer);
	}

	void TtsEngine::ProcessSentenceStreamingFromPlan(const ClausePlan&			      plan,
							 std::function<void(const int16_t*, int32_t)> onBuffer,
							 std::function<void(int32_t, const Frame&)>   onFrame) {
		const int32_t	     framesPerChunk = 10;
		std::vector<int16_t> audioChunk(framesPerChunk * _synth.s.SampFrameLen, 0);
		int32_t		     frameInChunk = 0;
		int32_t		     frameIndex	  = 0;

		auto emit = [&](const Frame& frame) {
			if(onFrame) {
				onFrame(frameIndex, frame);
			}
			Synthesizer_SynthesizeFrame(&_synth.s, frame, audioChunk.data(), frameInChunk * _synth.s.SampFrameLen);
			frameInChunk++;
			frameIndex++;

			if(frameInChunk >= framesPerChunk) {
				onBuffer(audioChunk.data(), (int32_t)audioChunk.size());
				audioChunk.assign(framesPerChunk * _synth.s.SampFrameLen, 0);
				frameInChunk = 0;
			}
		};
#if defined(__cpp_exceptions)
		// a sink exception (a stop request) must not unwind through C frames, so it stops the renderer and is rethrown here
		std::exception_ptr failure;
		auto		   onRendered = [&](const Frame* frame) -> bool {
			  try {
				  emit(*frame);
				  return true;
			  } catch(...) {
				  failure = std::current_exception();
				  return false;
			  }
		};
#else
		auto onRendered = [&](const Frame* frame) -> bool {
			emit(*frame);
			return true;
		};
#endif
		SpeechRenderer_RenderStreaming(
		    &_renderer, &plan, [](const Frame* frame, void* user) -> bool { return (*static_cast<decltype(onRendered)*>(user))(frame); }, &onRendered);
#if defined(__cpp_exceptions)
		if(failure) {
			std::rethrow_exception(failure);
		}
#endif

		if(frameInChunk > 0) {
			int32_t finalLen = frameInChunk * _synth.s.SampFrameLen;
			onBuffer(audioChunk.data(), finalLen);
		}
	}

	void TtsEngine::SpeakWithEvents(
	    const std::string& text,
	    void (*onChunk)(const int16_t*, int32_t, const PhonemeEvent*, int32_t,
			    const FormantEvent*, int32_t, void*),
	    void* userdata) {
		int32_t sampleOffset = 0;
		bool	rendered     = false;
		// 60 Hz tick counter, kept across clauses so the formant grid and its
		// timestamps stay absolute from the start of the utterance.
		int32_t tickIndex = 0;

		// Renders one clause plan, slicing its events into the chunks they fall in.
		auto speakPlan = [&](const ClausePlan& plan, bool wordStarts) {
			int32_t			  clauseStart = sampleOffset;
			std::vector<PhonemeEvent> events;
			std::vector<int32_t>	  onsets;
			int32_t			  frameOff = 0;
			for(int32_t i = 0; i < plan.PhonBufInIndex; i++) {
				int16_t phon	= plan.PhonBuf[i];
				bool	emitSil = phon == _SIL_ && (i == 0 || plan.PhonBuf[i - 1] != _SIL_);
				if(phon != _SIL_ || emitSil) {
					int32_t onset = sampleOffset + frameOff * _synth.s.SampFrameLen;
					bool	ws    = wordStarts && phon != _SIL_ &&
							(plan.PhonCtrlBuf[i] & kWord_Start) != 0;
					int64_t ctl    = plan.PhonCtrlBuf[i];
					uint8_t stress = (ctl & kPrimOrEmphStress) != 0 ? 1 : (ctl & kSecondaryStress) != 0 ? 2 : 0;
					events.emplace_back(phon, (float)onset / SampleRate, ws, stress);
					onsets.push_back(onset);
				}
				frameOff += plan.DurBuf[i];
			}
			int32_t planEnd = sampleOffset + frameOff * _synth.s.SampFrameLen;
			size_t	cursor	= 0;

			std::vector<FormantEvent> formantEvents;
			std::vector<int32_t>	  formantSamples;
			size_t			  formantCursor = 0;

			// Fresh renderer/synth per clause, matching the previous batched behavior.
			ResetSynthVoice();
			rendered = true;
			ProcessSentenceStreamingFromPlan(plan, [&](const int16_t* buf, int32_t len) {
                size_t first = cursor;
                size_t fFirst = formantCursor;
                // zero-duration tail events sit exactly on planEnd; flush with the final chunk
                int32_t limit = sampleOffset + len;
                if (limit >= planEnd) { limit = planEnd + 1; }
                while (cursor < onsets.size() && onsets[cursor] < limit) { cursor++; }
                while (formantCursor < formantSamples.size() && formantSamples[formantCursor] < limit) {
                    formantCursor++;
                }
                onChunk(buf, len, events.data() + first, (int32_t)(cursor - first),
                        formantEvents.data() + fFirst, (int32_t)(formantCursor - fFirst), userdata);
                sampleOffset += len; }, [&](int32_t frameIndex, const Frame& frame) {
                // emit the formant events
                int32_t frameStart = clauseStart + frameIndex * _synth.s.SampFrameLen;
                int32_t frameEnd = frameStart + _synth.s.SampFrameLen;
                float f1 = (float)Frame_PitchToHz(frame.F1);
                float f2 = (float)Frame_PitchToHz(frame.F2);
                float f3 = (float)Frame_PitchToHz(frame.F3);
                while (true) {
                    int32_t tickSample = (int32_t)(((int64_t)tickIndex * SampleRate + 30) / 60);
                    if (tickSample >= frameEnd) {
                        break;
                    }
                    formantEvents.emplace_back(tickIndex / 60.0f, f1, f2, f3);
                    formantSamples.push_back(tickSample);
                    tickIndex++;
                } });
			if(cursor < onsets.size() || formantCursor < formantSamples.size()) {
				// plan produced no audio frames; deliver its events with an empty chunk
				static const int16_t kEmpty = 0;
				onChunk(&kEmpty, 0, events.data() + cursor, (int32_t)(onsets.size() - cursor),
					formantEvents.data() + formantCursor,
					(int32_t)(formantSamples.size() - formantCursor), userdata);
			}
		};

		KlattschParser_ResetVoice(&_klattsch, &_voice);
		TempCppTools_Segments segments(text, &_klattsch);
		size_t lastContent = segments.size();
		for(size_t i = segments.size(); i-- > 0;)
			if(segments[i].Kind != TextCommands_kCmd) {
				lastContent = i;
				break;
			}
		for(size_t si = 0; si < segments.size(); si++) {
			const auto& seg = segments[si];
			if(seg.Kind == TextCommands_kCmd) {
				ApplyCommand(seg.Cmd);
				if(seg.Cmd.Type == TextCommands_kTone) {
					EmitTone(seg.Cmd.ToneArgs[0], seg.Cmd.Value, seg.Cmd.ToneArgs[1],
						 [&](const int16_t* buf, int32_t len) {
							 onChunk(buf, len, nullptr, 0, nullptr, 0, userdata);
							 sampleOffset += len;
						 });
					// increment the timer so tone doesnt desync events
					while(true) {
						int32_t tickSample = (int32_t)(((int64_t)tickIndex * SampleRate + 30) / 60);
						if(tickSample >= sampleOffset) {
							break;
						}
						tickIndex++;
					}
				}
				continue;
			}

			if(seg.Kind == TextCommands_kKlattschText) {
				auto tokens = TempCppTools_CompileKlattsch(&_klattsch, TempCppTools_SegText(seg));
				if(!tokens.empty()) {
					TempCppTools_ClausePlan plan;
					AudioProcessor_Process(&_be.s, tokens.data(), (int32_t)tokens.size(), 0, &plan.p);
					speakPlan(plan.p, false);
				}
				continue;
			}

			if(seg.Kind == TextCommands_kSinging) {
				TempCppTools_ClausePlan plan;
				AudioProcessor_ProcessSinging(&_be.s, seg.Singing, (int32_t)arrlen(seg.Singing), &plan.p);
				speakPlan(plan.p, false);
				continue;
			}

			_fe.TextToSentenceTokens(TempCppTools_SegText(seg),
						 [&](const std::vector<PhonemeToken>& tokens, int16_t endPunct, bool isLast) {
							 if(endPunct == 0 && si == lastContent && isLast)
								 endPunct = _Period_;
							 TempCppTools_ClausePlan plan;
							 AudioProcessor_Process(&_be.s, tokens.data(), (int32_t)tokens.size(), endPunct, &plan.p);
							 speakPlan(plan.p, true);
						 });
		}

		// the batched path left a fresh AudioProcessor behind; keep that post-state
		if(rendered) {
			_be = TempCppTools_AudioProcessor(_voice);
		}
	}

	// make a tone
	void TtsEngine::EmitTone(uint32_t freqHz, uint32_t freq2Hz, uint32_t durationMs,
				 const std::function<void(const int16_t*, int32_t)>& onBuffer) {
		if(durationMs == 0) {
			return;
		}

		int64_t freq = std::min<int64_t>((int64_t)freqHz, (int64_t)SampleRate * 9 / 20);
		int64_t total = ((int64_t)durationMs * SampleRate) / 1000;
		if(total < 1) {
			return;
		}

		const double kAmplitude = 8192.0;
		const double kTwoPi	= 6.28318530717958647692;

		int64_t fade	 = std::min<int64_t>(total / 2, (int64_t)SampleRate / 200);
		int64_t chunk	 = std::max<int64_t>(1, (int64_t)SampleRate / 50); // 20 ms
		double	phase	 = 0.0;
		double	phaseInc = kTwoPi * (double)freq / (double)SampleRate;

		std::vector<int16_t> buf;
		for(int64_t done = 0; done < total;) {
			int32_t n = (int32_t)std::min<int64_t>(chunk, total - done);
			buf.assign((size_t)n, 0);
			for(int32_t k = 0; k < n; k++) {
				int64_t idx  = done + k;
				double	gain = 1.0;
				if(fade > 0) {
					int64_t tail = total - 1 - idx;
					if(idx < fade) {
						gain = (double)idx / (double)fade;
					}
					if(tail < fade) {
						gain = std::min(gain, (double)tail / (double)fade);
					}
				}
				buf[(size_t)k] = (int16_t)std::lround(kAmplitude * gain * (std::sin(phase) + std::sin(kTwoPi * freq2Hz * idx / SampleRate)));
				phase += phaseInc;
				if(phase >= kTwoPi) {
					phase -= kTwoPi;
				}
			}
			onBuffer(buf.data(), n);
			done += n;
		}
	}

	void TtsEngine::ApplyCommand(const TextCommands_Command& cmd) {
		switch(cmd.Type) {
			case TextCommands_kRate:
				_voice.Rate = (int16_t)clamp11<int32_t>(cmd.Value, 40, 600);
				_be	    = TempCppTools_AudioProcessor(_voice);
				KlattschParser_ResetVoice(&_klattsch, &_voice);
				break;
			case TextCommands_kPitch:
				_voice.PitchHz	   = (int16_t)clamp11<int32_t>(cmd.Value, 40, 500);
				_be		   = TempCppTools_AudioProcessor(_voice);
				_synth.s.BasePitchHz = _voice.PitchHz;
				KlattschParser_ResetVoice(&_klattsch, &_voice);
				break;
			case TextCommands_kVolume:
				_voice.VGain = (int16_t)clamp11<int32_t>(cmd.Value, 0, 100);
				Synthesizer_ComputeGlotWave(&_synth.s, (int16_t)_voice.VGain);
				break;
			case TextCommands_kEffort:
				_fe.BaseEffort = (uint8_t)clamp11<int32_t>(cmd.Value, 1, 100);
				break;
			case TextCommands_kVoice:
				if(VoicePresets_TryGet(cmd.VoiceName, &_voice)) {
					RebuildPipeline();
					KlattschParser_ResetVoice(&_klattsch, &_voice);
				}
				break;
			case TextCommands_kTone:
				break;
			case TextCommands_kLanguage:
				_language = (Language)cmd.Value;
				_fe.Lang  = _language;
				break;
			case TextCommands_kCustom:
			{
				bool changed = false;
				for(size_t k = 0; k < arrlenu(cmd.Params); k++)
					changed |= VoicePresets_SetParam(&_voice, cmd.Params[k].Name, cmd.Params[k].Value);
				if(changed) {
					RebuildPipeline();
					KlattschParser_ResetVoice(&_klattsch, &_voice);
				}
				break;
			}
		}
	}

	void TtsEngine::RebuildPipeline() {
		_be = TempCppTools_AudioProcessor(_voice);
		ResetSynthVoice();
	}

	void TtsEngine::ResetSynthVoice() {
		SpeechRenderer_Init(&_renderer, &_voice);
		Synthesizer_Free(&_synth.s);
		Synthesizer_Init(&_synth.s, SampleRate);
		int16_t lo = _voice.LarynxOffset;
		// Parallel frication bank: baseline formants scaled by TractScale (small
		// tract -> higher frication). Not voice-tunable; user control was retired
		// since it harms intelligibility. F6pBW=1000 is the wide anti-whistle shelf.
		float	ts  = _voice.TractScale > 0 ? _voice.TractScale : 1.0f;
		int16_t f4p = (int16_t)clamp11<int32_t>((int32_t)(3650 * ts) + lo, 100, 8000);
		int16_t f5p = (int16_t)clamp11<int32_t>((int32_t)(4200 * ts) + lo, 100, 8000);
		int16_t f6p = (int16_t)clamp11<int32_t>((int32_t)(6800 * ts) + lo, 100, 8000);
		Synthesizer_SetVoice(&_synth.s, _voice.NGain, true,
				(int16_t)clamp11<int32_t>(_voice.F4Freq + lo, 100, 8000), _voice.F4BW,
				(int16_t)clamp11<int32_t>(_voice.F5Freq + lo, 100, 8000), _voice.F5BW,
				f4p, 150,
				f5p, 400,
				f6p, 1000,
				_voice.NasalBase, _voice.NasalBW,
				_voice.AGain, _voice.ACycle);
		_synth.s.Jitter	     = _voice.Jitter;
		_synth.s.Shimmer	     = _voice.Shimmer;
		_synth.s.Diplophonia   = _voice.Diplophonia;
		_synth.s.FryAmount     = _voice.FryAmount;
		_synth.s.SubglottalAmt = _voice.SubglottalAmt;
		_synth.s.BreathAmt     = _voice.BreathAmt;
		_synth.s.IdentityProfile = _voice.IdentityProfile;
		Synthesizer_OpenQuotient_set(&_synth.s, _voice.OpenQuotient);
		_synth.s.OQStressLink  = _voice.OQStressLink;
		_synth.s.OQF0Link	     = _voice.OQF0Link;
		_synth.s.BasePitchHz   = _voice.PitchHz;
		_synth.s.LarynxOffset  = lo;
		_synth.s.PharyngealAmt = _voice.PharyngealAmt;
		_synth.s.PitchOffsetHz = _voice.PitchOffsetHz;
		_synth.s.LipRounding   = _voice.LipRounding;
		Synthesizer_ComputeGlotWave(&_synth.s, (int16_t)_voice.VGain);
	}

} // namespace KonTalk
