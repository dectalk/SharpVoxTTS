#include "../include/PitchInterpolator.hpp"
#include "../include/SynthData.h"
#include "../include/stb_ds.h"
#include "../include/VoiceData.h"
#include "../include/Tables.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace KonTalk {

	static constexpr double	 kUnitsPerSemitone = 256.0 / 12.0 / 1.2; // range 120 gives table size
	static constexpr int32_t kPullLead	   = 3;			 // frames the output smoother lags
	static constexpr int32_t kCommandLead	   = 9;			 // smoother plus level filter

	PitchInterpolator::PitchInterpolator(const ClausePlan& plan)
	    : _plan(plan) {
		FujisakiPitchModel_Init(&_fuji);
		const PitchState& s = plan.Pitch;

		_nextPitchBufTime = s.NextPitchBufTime;
		_pitchBufOutIndex = s.PitchBufOutIndex;
		_curPitchBufTime  = s.CurPitchBufTime;

		_phonIndexTarg	  = s.PhonIndexTarg;
		_timeIntoPhonTarg = s.TimeIntoPhonTarg;
		_curPhonDurCc	  = s.CurPhonDurCc;
		_phonDurDelay	  = s.PhonDurDelay;

		_uvPhonPitchTarg  = 0;
		_phonPitchOffset1 = s.PhonPitchOffset1;

		_baselineStartOffset = s.BaselineStartOffset;
		_baselineEndOffset   = s.BaselineEndOffset;
		_downRampOffset	     = s.DownRampOffset;
		_downRampStep	     = s.DownRampStep;
		_rampSteps	     = std::vector<int64_t>(s.RampSteps, s.RampSteps + PitchState_kNumRampSteps);
		_curRamp	     = s.CurRamp;

		_vpIntonation	 = s.VpIntonation;
		_vpPitchRange	 = s.VpPitchRange;
		_vpBaselinePitch = s.VpBaselinePitch;

		_vibratoDepth1 = s.VibratoDepth1;
		_vibratoDepth2 = s.VibratoDepth2;
		_vibratoFreq   = s.VibratoFreq;
		_vibratoPhase1 = s.VibratoPhase1;

		_singing	   = s.Singing != 0;
		_hzGlide	   = s.HzGlide != 0;
		_musicalNoteActive = s.MusicalNoteActive != 0;
		_portamentoAccum   = s.PortamentoAccum;
		_portamentoStep	   = s.PortamentoStep;
		_newPortaTarget	   = s.NewPortaTarget != 0;
		_newSentence	   = s.NewSentence != 0;
		_speechRate	   = s.SpeechRate;

		_voiceNaturalPitch = s.VpBaselinePitch;

		// Fujisaki model knobs
		_vpFujiPhraseAmp	  = s.FujisakiPhraseAmpQ16;
		_vpFujiPrimaryAccentAmp	  = s.FujisakiPrimaryAccentAmpQ16;
		_vpFujiSecondaryAccentAmp = s.FujisakiSecondaryAccentAmpQ16;
		_vpFujiEmphaticAccentAmp  = s.FujisakiEmphaticAccentAmpQ16;
		_vpFujiMonoAccentDurScale = (double)s.FujisakiMonoAccentDurScalePct / 100.0;
		VoiceData base;
		VoiceData_Init(&base);
		_headScale	= (double)s.FujisakiHeadAccentAmpQ16 / base.FujisakiHeadAccentAmpQ16;
		_nuclearScale	= (double)s.FujisakiPrimaryAccentAmpQ16 / base.FujisakiPrimaryAccentAmpQ16;
		_finalFallScale = (double)s.FujisakiFinalDropPct / base.FujisakiFinalDropPct;
		_moraFallPitch	= 0;

		// clauses after a comma sit lower carrying declination across the sentence instead of recentering each clause on the same mean
		_clauseLevel = kContinuationClauseLevel * std::min<int32_t>(s.ClauseInSentence, 2);

		FujisakiPitchModel_Reset(&_fuji);
		_punctSmooth	 = 0;
		_f0Smooth	 = 0;
		_f0SmoothPrime	 = true;
		_clauseFrame	 = 0;
		_phraseFireFrame = 0;

		_controlF0	    = 0;
		_curPhonCtrlSinging = 0;
		_flutterPhaseA	    = 0;
		_flutterPhaseB	    = 0;
		_dbgFujiExcursion   = 0;
		_dbgPhraseResp	    = 0;
		_dbgAccentResp	    = 0;
		_dbgBaselineOffset  = 0;
		_dbgTotalOffset	    = 0;
		_punctOffset	    = 0;
		_fujiMeanOffset	    = 0;

		BuildFujiProsody();

		// Fire the clause-start phrase command
		FirePhraseCommand();
	}

	// fires the clause phrase command
	void PitchInterpolator::FirePhraseCommand() {
		double amp = (double)_vpFujiPhraseAmp / k100percent;
		if(_japanese) amp *= kJapanesePhraseScale;
		FujisakiPitchModel_Phrase(&_fuji, amp, kPhraseLenFrames);
	}

	int16_t PitchInterpolator::Step() {
		Interpolate_Pitch();
		return (int16_t)_controlF0;
	}

	void PitchInterpolator::DoNote(int32_t phonIndex) {
		_hzGlide	    = false;
		_curPhonCtrlSinging = GetPhonCtrl(phonIndex);

		int64_t ctrl = (phonIndex >= 0 && phonIndex < (int32_t)arrlenu(_plan.PhonCtrlBuf))
				   ? _plan.PhonCtrlBuf[phonIndex]
				   : 0;

		if((ctrl & kSingingPhon) == 0) {
			_musicalNoteActive = false;
		}

		int16_t note = (phonIndex >= 0 && phonIndex < (int32_t)arrlenu(_plan.UserNoteBuf))
				   ? _plan.UserNoteBuf[phonIndex]
				   : (int16_t)0;

		if(note != 0 && (ctrl & kSilenceDuration) == 0) {
			if((ctrl & kSingingPhon) != 0) {
				if(note < 0) {
					int32_t targetPitch = HzToPitch(-note);
					int32_t curPitch    = (int32_t)(_portamentoAccum >> 16);
					int32_t frames	    = (phonIndex < (int32_t)arrlenu(_plan.DurBuf)) ? _plan.DurBuf[phonIndex] : 1;
					if(frames < 1) {
						frames = 1;
					}
					_vpBaselinePitch = targetPitch;
					_portamentoStep	 = ((int64_t)(targetPitch - curPitch) << 16) / frames;
					_newPortaTarget	 = true;
					_hzGlide	 = true;
				} else {
					int32_t targetPitch = HzToPitch(note);
					_vpBaselinePitch    = targetPitch;
					_portamentoStep	    = 0;
					_newPortaTarget	    = true;
					_musicalNoteActive  = true;
				}
			} else {
				int32_t n = (note & 0xFF) << 8;
				if(n != 0x7F00) {
					_vpBaselinePitch = _voiceNaturalPitch + ((n * 0x1555) >> 16);
					if(_vpBaselinePitch < 0) {
						_vpBaselinePitch = 0;
					}
				}
			}
		} else if((ctrl & kSilenceDuration) == 0 && (ctrl & kSingingPhon) != 0 && (ctrl & kSingingDuration) != 0 && GetPhon(phonIndex) != _SIL_) {
			// if no pitch specified, hold the last pitch
			_vpBaselinePitch   = _voiceNaturalPitch;
			_portamentoStep	   = 0;
			_newPortaTarget	   = true;
			_musicalNoteActive = true;
		}
	}

	int32_t PitchInterpolator::HzToPitch(int32_t hz) {
		if(hz <= 0) {
			return 0;
		}
		int32_t freq, fk;
		if(hz < 50) {
			freq = hz << 4;
			fk   = 0x000;
		} else if(hz < 100) {
			freq = hz << 3;
			fk   = 0x100;
		} else if(hz < 200) {
			freq = hz << 2;
			fk   = 0x200;
		} else if(hz < 400) {
			freq = hz << 1;
			fk   = 0x300;
		} else if(hz < 800) {
			freq = hz;
			fk   = 0x400;
		} else if(hz < 1600) {
			freq = hz >> 1;
			fk   = 0x500;
		} else if(hz < 3200) {
			freq = hz >> 2;
			fk   = 0x600;
		} else {
			freq = hz >> 3;
			fk   = 0x700;
		}

		int32_t ratio = ((freq - 400) * 2621) >> 11;
		if(ratio < 0) {
			ratio = 0;
		}
		if(ratio >= Tables_kLogarithmBase2TableLength) {
			ratio = Tables_kLogarithmBase2TableLength - 1;
		}
		return Tables_LogarithmBase2Table[ratio] + fk;
	}

	int16_t PitchInterpolator::GetPhon(int32_t index) const {
		if(index >= 0 && index < _plan.PhonBufInIndex) {
			return _plan.PhonBuf[index];
		}
		return _SIL_;
	}

	int64_t PitchInterpolator::GetPhonCtrl(int32_t index) const {
		if(index >= 0 && index < _plan.PhonBufInIndex) {
			return _plan.PhonCtrlBuf[index];
		}
		return 0;
	}

	// Fires all pitch-buffer events due this frame (speech and singing alike)
	void PitchInterpolator::FirePitchEvents() {
		bool collect = true;
		do {
			if(_curPitchBufTime >= _nextPitchBufTime && _pitchBufOutIndex < (int32_t)_plan.PitchBufInIndex) {
				int32_t evAmp	= _plan.PitchBufFreq[_pitchBufOutIndex];
				int32_t evFlags = _plan.PitchBufFlags[_pitchBufOutIndex];
				int32_t evDuration = _plan.PitchBufDuration[_pitchBufOutIndex];

				_curPitchBufTime -= _nextPitchBufTime;
				_pitchBufOutIndex++;
				_nextPitchBufTime = _plan.PitchBufTime[_pitchBufOutIndex];

				if((evFlags & kResetDecline) != 0) {
					_downRampOffset = 0;
				} else if((evFlags & kPhraseReset) != 0) {
					_downRampOffset = (int64_t)(_baselineStartOffset - _baselineEndOffset) << 14;
					if(_curRamp < (int32_t)_rampSteps.size() - 1) {
						_curRamp++;
					}
					_downRampStep = _rampSteps[_curRamp];
					// Fresh phrase command; filters start from rest
					FujisakiPitchModel_Reset(&_fuji);
					FujisakiPitchModel_PrimeLevel(&_fuji, CommandAt(_clauseFrame + kCommandLead));
					FirePhraseCommand();
					_phraseFireFrame = _clauseFrame;
					_punctSmooth	 = 0;
					_f0Smooth	 = 0;
					_f0SmoothPrime	 = true;
					_punctOffset	 = 0;
				} else if((evFlags & kPitchBoundry_Flg) != 0) {
					_punctOffset = evAmp;
				} else {
					FireAccentEvent((int16_t)evFlags, evDuration);
				}
			} else {
				collect = false;
			}
		} while(collect);
	}

	// One frame of intonation: declination + userPitch + Fujisaki phrase/accent
	// + smoothed boundary tone + clause-final shaping (raw log-pitch offset).
	int32_t PitchInterpolator::ComputeIntonationOffset(int32_t userPitch) {
		// Declination ramp (linear in log-pitch = exponential F0 decay)
		int32_t baseLineOffset = _baselineStartOffset - (int32_t)(_downRampOffset >> 16) + userPitch;
		if(_japanese) baseLineOffset = userPitch; // no declination ramp
		_dbgBaselineOffset     = baseLineOffset - userPitch;
		if(baseLineOffset > _baselineEndOffset) {
			_downRampOffset += _downRampStep;
		}

		// Fujisaki phrase + accent filter responses (nepers -> pitch units)
		FujisakiPitchModel_Level(&_fuji, CommandAt(_clauseFrame + kCommandLead));
		double	ySum	      = FujisakiPitchModel_Step(&_fuji);
		int32_t fujiExcursion = (int32_t)(ySum * kPitchUnitsPerNeper);
		_dbgPhraseResp	      = (int32_t)(FujisakiPitchModel_PhraseResp(&_fuji) * kPitchUnitsPerNeper);
		_dbgAccentResp	      = (int32_t)(FujisakiPitchModel_AccentResp(&_fuji) * kPitchUnitsPerNeper);

		// Japanese statements fall from last stressed mora, English falls by command
		int32_t shaping = 0;
		int16_t punct	= _plan.EndPunctuation;
		if(_moraFallPitch != 0 && (punct == 0 || punct == _Period_) && _lastVowelDur > 0 && _clauseFrame >= _lastVowelStartFrame) {
			// fall completes at 80% of span then holds
			int32_t span = std::max<int32_t>(1, _lastVowelDur * 80 / 100);
			int32_t frac = std::min<int32_t>(65536, ((_clauseFrame - _lastVowelStartFrame) << 16) / span);
			shaping	     = ((_moraFallPitch * frac) >> 16) / 2; // Japanese sentence ends fall about half as far
		}

		_punctSmooth	  = (_punctSmooth * 7 + (_punctOffset + shaping)) >> 3;
		int32_t excursion = fujiExcursion + _punctSmooth + (int32_t)(PullAt(_clauseFrame + kPullLead) * kUnitsPerSemitone);
		_dbgFujiExcursion = excursion;

		return baseLineOffset + excursion;
	}

	// semitones at vowel start and end
	struct VowelRule {
		double onset;
		double end;
	};
	// first, middle, last content word
	static const VowelRule kAccent[3]	= {{2.61, 2.95}, {2.08, 1.95}, {2.35, 1.82}};
	static const VowelRule kAfterAccent[3]	= {{2.50, 1.63}, {1.68, 0.56}, {-0.06, -0.05}};
	static const VowelRule kBeforeAccent[3] = {{0.87, 0.28}, {1.25, 0.76}, {1.12, 0.66}};
	static const VowelRule kFunction[3]	= {{0.82, 0.34}, {0.97, 0.30}, {0.14, 0.30}}; // before, between, after content words
	static const VowelRule kDecline		= {-1.94, -1.72}; // pressure decay supplies the rest
	static const VowelRule kAccentDecline	= {0.37, -0.57};
	static const VowelRule kFinalFall	= {-0.90, -2.40}; // pressure release supplies the rest of the drop
	static const VowelRule kEmphatic	= {-0.50, -2.50}; // emphatic syllable starts on its effort peak and glides down
	static const double    kEffortAccentRange = 2.0;    // accent size gain per unit of effort above conversational
	// context
	static const VowelRule kOpening[4]   = {{0.73, 0.76}, {0.82, 0.94}, {0.89, 0.88}, {0.49, 0.49}}; // first unaccented syllables
	static const VowelRule kLongOpening  = {0.30, 0.42}; // second and third syllable, scaled by syllables past ten per eight, negative when shorter
	static const VowelRule kObject	     = {-0.69, -0.60};
	static const VowelRule kNegative     = {0.39, 1.23};
	static const VowelRule kTo	     = {0.88, 0.47};
	static const VowelRule kWordEnd[3]   = {{-0.61, -0.37}, {-0.76, -0.51}, {-1.28, -0.85}}; // last syllable of words of two, three, four or more
	static const VowelRule kFarAccent    = {0.03, 0.17};
	static const VowelRule kLongRun	     = {-0.18, -0.26}; // third or later content word in a row
	static const VowelRule kFarNext	     = {0.24, 0.22}; // three or more syllables to next accent
	static const VowelRule kSecondWord   = {0.34, 0.11};

	// held up to last syllable before comma, which drops, then low restart
	static const VowelRule kBeforeComma[3] = {{0.26, -0.75}, {0.72, 0.78}, {0.39, 0.69}}; // last, second and third from last
	static const VowelRule kAfterComma[3]  = {{-0.66, -0.73}, {-0.63, -0.51}, {-0.08, -0.03}};

	// consonant and vowel pull on F0, on top of phoneme pitch table
	static const VowelRule kAfterVoiceless = {0.58, 0.20};
	static const VowelRule kAfterSonorant  = {-0.42, -0.10}; // liquid, glide, nasal or vowel
	static const VowelRule kAfterSilence   = {-0.33, -0.53};
	static const VowelRule kLowDiphthong   = {-0.25, -0.24}; // AY EY AW
	static const VowelRule kLowFront       = {-0.20, -0.22}; // AE
	static const VowelRule kSchwa	       = {0.31, 0.35};

	// semitones off vowel after accent, sharpens post-accent fall, share of it falls inside accent
	static constexpr double kPostAccentDrop = 2.2;
	static constexpr double kAccentFallShare = 0.5;
	// level vowel arch, semitones and share of vowel
	static constexpr double kArchLevelSpan = 0.5, kArchBase = 0.5, kArchPerMs = 0.01, kArchMax = 2.5, kArchPeak = 0.75;

	void PitchInterpolator::BuildCommands(const std::vector<double>& standing) {
		int16_t punct	= _plan.EndPunctuation;
		bool	question = punct == _Quest_ || punct == _Tilde_;

		struct Vowel {
			int32_t phon, word;
			bool	primary;
		};
		std::vector<Vowel> vowels;
		std::vector<bool>  content;
		for(int32_t i = 0; i < _plan.PhonBufInIndex; i++) {
			int64_t ctrl = GetPhonCtrl(i);
			if((ctrl & kJapaneseMora) != 0 || GetPhon(i) == _SIL_) {
				continue;
			}
			if(content.empty() || (ctrl & kBoundryTypeField) == kWord_Start) {
				content.push_back((ctrl & kContent_Word) != 0);
			}
			if((Tables_GetFeatureFlags(GetPhon(i)) & kVowelF) != 0) {
				vowels.push_back({i, (int32_t)content.size() - 1, (ctrl & kPrimOrEmphStress) != 0});
			}
		}
		if(vowels.empty()) {
			return;
		}
		int32_t first = -1, last = -1;
		for(const Vowel& v : vowels) {
			if(content[v.word]) {
				first = first < 0 ? v.word : first;
				last  = v.word;
			}
		}

		// content word order in clause and in its unbroken run
		std::vector<int32_t> order(content.size(), 0), run(content.size(), 0);
		for(size_t w = 0, seen = 0; w < content.size(); w++) {
			if(content[w]) {
				order[w] = (int32_t)++seen;
				run[w]	 = w > 0 ? run[w - 1] + 1 : 1;
			}
		}

		std::vector<int32_t> syllables(content.size(), 0);
		for(const Vowel& v : vowels) {
			syllables[v.word]++;
		}

		int32_t accented   = -1; // word whose accent has passed
		size_t	lastAccent = vowels.size();
		int32_t inWord	   = 0;
		for(size_t n = 0; n < vowels.size(); n++) {
			const Vowel& v	  = vowels[n];
			double	     pos  = vowels.size() > 1 ? (double)n / (double)(vowels.size() - 1) : 0.0;
			int32_t	     zone = v.word == last ? 2 : v.word == first ? 0 : 1;
			VowelRule    rule, pull = {0.0, 0.0};
			auto	     add = [&](const VowelRule& r, double amount) {
				rule.onset += amount * r.onset;
				rule.end += amount * r.end;
			};
			inWord		  = n > 0 && vowels[n - 1].word == v.word ? inWord + 1 : 0;
			bool accent	  = content[v.word] && v.primary && accented != v.word;
			if(!content[v.word]) {
				rule = kFunction[first < 0 ? 1 : v.word < first ? 0 : v.word > last ? 2 : 1];
				int64_t kind = GetPhonCtrl(v.phon) & kPitchWordField;
				if(kind != 0) {
					add(kind == kPitchObject ? kObject : kind == kPitchNegative ? kNegative : kTo, 1.0);
				}
			} else if(accent) {
				rule = kAccent[zone];
				size_t next = n + 1;
				while(next < vowels.size() && !(content[vowels[next].word] && vowels[next].primary && vowels[next].word != v.word)) {
					next++;
				}
				add(kLongRun, run[v.word] >= 3 ? 1.0 : 0.0);
				add(kFarNext, next < vowels.size() && next - n >= 3 ? 1.0 : 0.0);
				add(kSecondWord, order[v.word] == 2 ? 1.0 : 0.0);
				add(kFarAccent, lastAccent < n && n - lastAccent >= 4 ? 1.0 : 0.0);
				// accent size follows voice, yes/no questions get low nuclear accent
				double size = zone == 2 ? _nuclearScale * (question ? kQuestionNuclearScale : 1.0) : _headScale;
				if((GetPhonCtrl(v.phon) & kSpanishWord) != 0) {
					size *= zone == 2 ? (question ? 1.0 : kSpanishNuclearScale) : kSpanishHeadScale;
				}
				// effort widens accent range, loud speech swings further and soft speech flattens
				int32_t eff = v.phon < (int32_t)arrlenu(_plan.EffortBuf) && _plan.EffortBuf[v.phon] != 0 ? _plan.EffortBuf[v.phon] : 50;
				size *= std::max(0.5, 1.0 + kEffortAccentRange * (eff - 50) / 50.0);
				rule.onset  = kFunction[1].onset + size * (rule.onset - kFunction[1].onset);
				rule.end    = kFunction[1].end + size * (rule.end - kFunction[1].end);
				accented   = v.word;
				lastAccent = n;
			} else {
				rule = accented == v.word ? kAfterAccent[zone] : kBeforeAccent[zone];
				if(accented == v.word && inWord + 1 == syllables[v.word]) {
					add(kWordEnd[std::min<int32_t>(syllables[v.word], 4) - 2], 1.0);
				}
			}
			int32_t  before	     = v.phon > 0 ? GetPhon(v.phon - 1) : static_cast<int16_t>(_SIL_);
			uint32_t beforeFlags = Tables_GetFeatureFlags(before);
			int32_t  vowel	     = GetPhon(v.phon);
			if(before == _SIL_) {
				pull = kAfterSilence;
			} else if((beforeFlags & kVoicedF) == 0) {
				pull = kAfterVoiceless;
			} else if((beforeFlags & (kVowelF | kSonorantF | kNasalF | kLiqGlideF)) != 0) {
				pull = kAfterSonorant;
			}
			if(vowel == _AY_ || vowel == _EY_ || vowel == _AW_) {
				pull = {pull.onset + kLowDiphthong.onset, pull.end + kLowDiphthong.end};
			} else if(vowel == _AE_) {
				pull = {pull.onset + kLowFront.onset, pull.end + kLowFront.end};
			} else if(vowel == _AX_) {
				pull = {pull.onset + kSchwa.onset, pull.end + kSchwa.end};
			}
			size_t left = vowels.size() - 1 - n;
			if(punct == _Comma_ && left < 3) {
				add(kBeforeComma[left], 1.0);
			}
			if(_plan.Pitch.ClauseInSentence > 0 && n < 3 && !(punct == _Comma_ && left == 0)) {
				add(kAfterComma[n], 1.0);
			}
			bool opening = _plan.Pitch.ClauseInSentence == 0;
			if(opening && !accent && n < 4) {
				add(kOpening[n], 1.0);
			}
			if(opening && (n == 1 || n == 2)) {
				add(kLongOpening, std::max(-1.0, std::min(1.0, ((double)vowels.size() - 10.0) / 8.0)));
			}
			bool   final = n + 1 == vowels.size();
			double fall  = final && !question && punct != _Comma_ ? _finalFallScale : 0.0; // boundary rise takes over
			double on    = rule.onset + pos * (kDecline.onset + (accent ? kAccentDecline.onset : 0.0)) + fall * kFinalFall.onset;
			double end   = rule.end + pos * (kDecline.end + (accent ? kAccentDecline.end : 0.0)) + fall * kFinalFall.end;
			if(!final && !accent && n > 0 && lastAccent == n - 1) {
				on -= kPostAccentDrop;
				end -= kPostAccentDrop;
			}
			bool emphatic = accent && (GetPhonCtrl(v.phon) & kStressField) == kEmphaticStress;
			if(emphatic) {
				on += kEmphatic.onset;
				end += kEmphatic.end;
			}
			if(accent && !final && n + 1 < vowels.size()) {
				// fall starts inside accented vowel
				end -= kAccentFallShare * kPostAccentDrop;
			}
			int32_t from = _phonStartFrame[v.phon], to = _phonStartFrame[v.phon + 1];
			int32_t mid  = (from + to) / 2;
			// default voice phrase and ramp are part of table level
			auto level = [&](int32_t frame, double st) {
				return (st * kUnitsPerSemitone - standing[frame]) / kPitchUnitsPerNeper;
			};
			_commands.push_back({from, level(from, on)});
			if(emphatic) {
				// lengthened emphatic vowel glides down across its length instead of stepping at the middle
				for(int32_t k = 1; k <= 4; k++) {
					int32_t f = from + (to - from) * k / 4;
					_commands.push_back({f, level(f, on + (end - on) * k / 4.0)});
				}
			} else {
				_commands.push_back({mid, level(mid, end)});
			}
			int32_t inset = (to - from) / 8; // pulls are quarter averages
			_pulls.push_back({from + inset, pull.onset});
			_pulls.push_back({to - inset, pull.end});
			if(!accent && std::fabs(end + pull.end - on - pull.onset) < kArchLevelSpan) {
				// level vowel arches up, peak past middle, larger on longer vowel and sonorant coda
				int32_t stop = to;
				if((Tables_GetFeatureFlags(GetPhon(v.phon + 1)) & (kLiqGlideF | kNasalF)) != 0 && v.phon + 2 < _plan.PhonBufInIndex &&
				   (Tables_GetFeatureFlags(GetPhon(v.phon + 2)) & kVowelF) == 0) {
					stop = _phonStartFrame[v.phon + 2];
				}
				double ms    = (double)(stop - from) * kFrameTime;
				double arch  = std::min(kArchMax, kArchBase + kArchPerMs * ms);
				int32_t peak = from + (int32_t)((stop - from) * kArchPeak);
				double t     = std::max(0.0, std::min(1.0, (double)(peak - from - inset) / std::max<int32_t>(1, to - from - 2 * inset)));
				_pulls.push_back({peak, pull.onset + t * (pull.end - pull.onset) + arch});
			}
		}
		// Japanese stretches run on pulses alone
		for(int32_t i = 0; i < _plan.PhonBufInIndex; i++) {
			bool mora = (GetPhonCtrl(i) & kJapaneseMora) != 0;
			if(mora && (Tables_GetFeatureFlags(GetPhon(i)) & kVowelF) != 0) {
				_commands.push_back({_phonStartFrame[i], 0.0});
				_pulls.push_back({_phonStartFrame[i], 0.0});
			}
		}
		auto earlier = [](const PitchPoint& a, const PitchPoint& b) { return a.frame < b.frame; };
		std::stable_sort(_commands.begin(), _commands.end(), earlier);
		std::stable_sort(_pulls.begin(), _pulls.end(), earlier);
	}

	double PitchInterpolator::CommandAt(int32_t frame) const {
		double level = _commands.empty() ? 0.0 : _commands.front().level;
		for(const PitchPoint& c : _commands) {
			if(c.frame > frame) {
				break;
			}
			level = c.level;
		}
		return level;
	}

	double PitchInterpolator::PullAt(int32_t frame) const {
		if(_pulls.empty()) {
			return 0.0;
		}
		if(frame <= _pulls.front().frame) {
			return _pulls.front().level;
		}
		for(size_t i = 1; i < _pulls.size(); i++) {
			const PitchPoint& a = _pulls[i - 1];
			const PitchPoint& b = _pulls[i];
			if(frame < b.frame) {
				double u = (double)(frame - a.frame) / (double)(b.frame - a.frame);
				return a.level + (b.level - a.level) * u * u * (3.0 - 2.0 * u);
			}
		}
		return _pulls.back().level;
	}

	// Precomputes per-word vowel data, the last-vowel window, and the clause
	// mean offset by replaying the intonation profile.
	void PitchInterpolator::BuildFujiProsody() {
		const int32_t n = _plan.PhonBufInIndex;
		for(int32_t i = 0; i < n; ++i) {
			if((GetPhonCtrl(i) & kJapaneseMora) != 0) _japanese = true;
		}
		_wordNuclei.assign((size_t)n, 0);
		_phonStartFrame.assign((size_t)n + 1, 0);
		{
			int32_t acc = 0;
			for(int32_t i = 0; i < n; ++i) {
				_phonStartFrame[i] = acc;
				acc += (i < (int32_t)arrlenu(_plan.DurBuf)) ? _plan.DurBuf[i] : 0;
			}
			_phonStartFrame[n] = acc;
		}
		_lastVowelStartFrame = 0;
		_lastVowelDur	     = 0;

		int32_t lastVowelIdx = -1;
		size_t	wordBegin    = 0;
		for(int32_t i = 0; i <= n; ++i) {
			bool isEnd = (i == n) ||
				     (i > 0 && (_plan.PhonCtrlBuf[i] & kBoundryTypeField) == kWord_Start && _plan.PhonBuf[i] != _SIL_);
			if(isEnd) {
				int32_t nuclei = 0;
				for(int32_t j = (int32_t)wordBegin; j < i; ++j) {
					if((Tables_GetFeatureFlags(GetPhon(j)) & kVowelF) != 0) {
						++nuclei;
					}
				}
				for(int32_t j = (int32_t)wordBegin; j < i; ++j) {
					_wordNuclei[j]	   = nuclei;
					int16_t p	   = GetPhon(j);
					// anchor the final fall on the last stressed nuclear vowel
					if((Tables_GetFeatureFlags(p) & kVowelF) != 0 && (GetPhonCtrl(j) & kPrimOrEmphStress) != 0) {
						lastVowelIdx = j;
					}
				}
				if(i < n) {
					wordBegin = (size_t)i;
				}
			}
		}

		if(lastVowelIdx >= 0 && lastVowelIdx < (int32_t)arrlenu(_plan.DurBuf)) {
			for(int32_t i = 0; i < lastVowelIdx; ++i) {
				if(i < (int32_t)arrlenu(_plan.DurBuf)) {
					_lastVowelStartFrame += _plan.DurBuf[i];
				}
			}
			_lastVowelDur = _plan.DurBuf[lastVowelIdx];
			if((GetPhonCtrl(lastVowelIdx) & kJapaneseMora) != 0) {
				_moraFallPitch = (int32_t)(std::log(1.0 - std::min(0.99, _plan.Pitch.FujisakiFinalDropPct / 100.0)) * kPitchUnitsPerNeper);
			}
			// stretch the fall to the end of the last voiced phone
			for(int32_t i = n - 1; i > lastVowelIdx; --i) {
				if(GetPhon(i) != _SIL_ && (Tables_GetFeatureFlags(GetPhon(i)) & kVoicedF) != 0) {
					_lastVowelDur = _phonStartFrame[i + 1] - _lastVowelStartFrame;
					break;
				}
			}
		}

		const int32_t totalFrames = _phonStartFrame[(size_t)n];
		// phrase command and ramp contribution at default voice size
		std::vector<double> standing((size_t)totalFrames + 1, 0.0);
		VoiceData base;
		VoiceData_Init(&base);
		double span	 = _baselineStartOffset - _baselineEndOffset;
		double rampScale = span > 0.0 ? 2.0 * base.BaselineFall / span : 0.0;
		// default phrase size even when voice has none, so phrase amp 0 is not a special case
		int32_t voicePhraseAmp = _vpFujiPhraseAmp;
		_vpFujiPhraseAmp       = base.FujisakiPhraseAmpQ16;
		RestorePitchState();
		FirePhraseCommand();
		for(int32_t f = 0; f < totalFrames; ++f) {
			FirePitchEvents();
			ComputeIntonationOffset(0);
			standing[f] = FujisakiPitchModel_PhraseResp(&_fuji) * kPitchUnitsPerNeper + (_dbgBaselineOffset - (_baselineStartOffset + _baselineEndOffset) * 0.5) * rampScale;
			_curPitchBufTime++;
			_clauseFrame++;
		}
		_vpFujiPhraseAmp = voicePhraseAmp;
		BuildCommands(standing);

		// Remove mean intonation so PitchHz stays the average pitch.
		int64_t sum	    = 0;
		int32_t voicedCount = 0;
		int32_t phonIdx	    = 0;
		RestorePitchState();
		FujisakiPitchModel_PrimeLevel(&_fuji, CommandAt(0));
		FirePhraseCommand();
		for(int32_t f = 0; f < totalFrames; ++f) {
			FirePitchEvents();
			int32_t off = ComputeIntonationOffset(0);
			_curPitchBufTime++;
			_clauseFrame++;
			// Frame -> phoneme walk (monotonic)
			while(phonIdx + 1 < (int32_t)_phonStartFrame.size() && _phonStartFrame[(size_t)phonIdx + 1] <= f) {
				phonIdx++;
			}
			// final fall excluded so mean does not cancel it
			if(phonIdx < _plan.PhonBufInIndex && !(_lastVowelDur > 0 && f >= _lastVowelStartFrame) && (Tables_GetFeatureFlags(GetPhon(phonIdx)) & kVoicedF) != 0) {
				sum += off;
				voicedCount++;
			}
		}
		_fujiMeanOffset = voicedCount > 0 ? (int32_t)std::llround((double)sum / voicedCount) : 0;
		RestorePitchState();
		FujisakiPitchModel_PrimeLevel(&_fuji, CommandAt(0));
	}

	void PitchInterpolator::RestorePitchState() {
		const PitchState& ps = _plan.Pitch;
		FujisakiPitchModel_Reset(&_fuji);
		_punctSmooth	  = 0;
		_punctOffset	  = 0;
		_curPitchBufTime  = ps.CurPitchBufTime;
		_nextPitchBufTime = ps.NextPitchBufTime;
		_pitchBufOutIndex = ps.PitchBufOutIndex;
		_downRampOffset	  = ps.DownRampOffset;
		_curRamp	  = ps.CurRamp;
		_downRampStep	  = ps.DownRampStep;
		_clauseFrame	  = 0;
		_phraseFireFrame  = 0;
		_f0Smooth	  = 0;
		_f0SmoothPrime	  = true;
	}

	// Fires one accent command from a pitch-buffer event
	void PitchInterpolator::FireAccentEvent(int16_t flags, int32_t durationFrames) {
		int32_t phon = 0;
		{
			int32_t evFrame = _clauseFrame + 1;
			size_t	lo = 0, hi = _phonStartFrame.size();
			while(lo + 1 < hi) {
				size_t mid = (lo + hi) >> 1;
				if(_phonStartFrame[mid] <= evFrame) {
					lo = mid;
				} else {
					hi = mid;
				}
			}
			phon = (int32_t)lo;
		}

		double	   amp	    = 0.0;
		const bool japanese = (flags & kPitchJapanese_Flg) != 0;
		if((flags & kPitchRiseFall_Flg) != 0) {
			amp = (double)_vpFujiPrimaryAccentAmp / k100percent;
			if(japanese) amp *= kJapaneseAccentScale;
		} else if((flags & kPitchStress_Flg) != 0) {
			// Emphatic vs pronoun accent, told apart via the phoneme's controls
			bool emphatic = (GetPhonCtrl(phon) & kEmphaticStress) != 0;
			amp	      = (double)(emphatic ? _vpFujiEmphaticAccentAmp : _vpFujiSecondaryAccentAmp) / k100percent;
		}
		if(amp <= 0.0) return;

		// Clause-start de-accenting
		if(!japanese) {
			double phraseAmp = (double)_vpFujiPhraseAmp / k100percent;
			if(phraseAmp > 0.0) {
				double humpFrac = FujisakiPitchModel_PhraseResp(&_fuji) / phraseAmp;
				if(humpFrac > 1.0) humpFrac = 1.0;
				int32_t sincePhrase = _clauseFrame - _phraseFireFrame;
				double	timeFrac    = 1.0 - (double)sincePhrase / kPhraseHumpFrames;
				if(timeFrac < 0.0) timeFrac = 0.0;
				if(timeFrac > 1.0) timeFrac = 1.0;
				if(humpFrac < timeFrac) humpFrac = timeFrac;
				if(humpFrac > 0.0) {
					amp *= (1.0 - kPhraseStartAccentScale * humpFrac);
				}
			}
		}
		if(amp <= 0.0) return;

		// Pulse length = vowel duration, clamped to a window
		int32_t dur = durationFrames;
		if(japanese) {
			if((flags & kPitchPrePause_Flg) == 0) {
				dur += kJapaneseAccentHang;
			} else if(dur < kJapaneseAccentHang + 1) {
				dur = kJapaneseAccentHang + 1; // a short phrase before a pause still gets its peak
			}
		} else {
			if(dur < kMinAccentPulseFrames) dur = kMinAccentPulseFrames;
			if(dur > kMaxAccentPulseFrames) dur = kMaxAccentPulseFrames;
		}
		if(!japanese && _vpFujiMonoAccentDurScale > 0.0 && _vpFujiMonoAccentDurScale < 1.0 && phon >= 0 && phon < (int32_t)_wordNuclei.size() && _wordNuclei[phon] == 1) {
			dur = (int32_t)(dur * _vpFujiMonoAccentDurScale);
			if(dur < 12) dur = 12;
		}

		// English rises over whole pulse so peak lands at vowel onset, Japanese keeps short attack for mora rises
		int32_t attack = dur;
		if(japanese) {
			attack = dur / 4;
			if(attack < 4) attack = 4;
			if(attack > FujisakiPitchModel_kDefaultAccentLenFrames) {
				attack = FujisakiPitchModel_kDefaultAccentLenFrames;
			}
		}

		FujisakiPitchModel_Accent(&_fuji, amp, dur, attack);
	}

	void PitchInterpolator::Interpolate_Pitch() {
		FirePitchEvents();

		if(!_singing) {
			int32_t userPitch = (_phonIndexTarg >= 0 && _phonIndexTarg < (int32_t)arrlenu(_plan.UserPitchBuf))
						? _plan.UserPitchBuf[_phonIndexTarg]
						: 0;
			int32_t intonBase = ComputeIntonationOffset(userPitch);

			// Phoneme target advance lookahead
			if(_timeIntoPhonTarg > _curPhonDurCc + _phonDurDelay && _phonIndexTarg < _plan.PhonBufInIndex) {
				_timeIntoPhonTarg -= _curPhonDurCc;
				_phonIndexTarg++;
				_curPhonDurCc = (_phonIndexTarg < (int32_t)arrlenu(_plan.DurBuf)) ? _plan.DurBuf[_phonIndexTarg] : 0;
				_phonDurDelay = 0;

				int32_t curPhon = GetPhon(_phonIndexTarg);
				uint32_t curFlags  = Tables_GetFeatureFlags(curPhon);
				int32_t	 nextPhon  = GetPhon(_phonIndexTarg + 1);
				uint32_t nextFlags = Tables_GetFeatureFlags(nextPhon);

				int32_t phonPitchOffset = Tables_GetPitch(curPhon) >> 1;

				if((nextFlags & kVoicedF) == 0) {
					_phonDurDelay = 25 / kFrameTime; // 5
				}

				if((curFlags & kVoicedF) != 0) {
					_phonPitchOffset1 = phonPitchOffset << 1;
					_uvPhonPitchTarg  = 0;
				} else {
					_uvPhonPitchTarg  = phonPitchOffset;
					_phonPitchOffset1 = 0;
					if((curFlags & kStopF) != 0) {
						_phonDurDelay = 30 / kFrameTime; // 6
					} else {
						_phonDurDelay = 0;
					}
				}
			}

			// Scale around the clause mean so PitchHz stays the average pitch
			int32_t totalOffset = (int32_t)(((int64_t)(intonBase - _fujiMeanOffset + _clauseLevel) * _vpIntonation) >> 16);
			totalOffset	    = (int16_t)totalOffset; // preserve C short-truncation behaviour
			_dbgTotalOffset	    = totalOffset;
			_controlF0	    = (int32_t)((((int64_t)totalOffset * _vpPitchRange) >> 16) + _vpBaselinePitch);

			// Phoneme onset spikes (range-independent, applied post-scaling)
			_controlF0 += _phonPitchOffset1;
			_phonPitchOffset1 = (int32_t)(((int64_t)_phonPitchOffset1 * 98 * pct) >> 16);
			_controlF0 += _uvPhonPitchTarg;
			_uvPhonPitchTarg = (int32_t)(((int64_t)_uvPhonPitchTarg * 98 * pct) >> 16);

			// Vibrato
			_vibratoPhase1	  = (int32_t)(_vibratoPhase1 + _vibratoFreq) & 0x00FFFFFF;
			double	phaseNorm = (double)_vibratoPhase1 / 16777216.0;
			double	angle	  = phaseNorm * 2.0 * M_PI;
			int32_t vibrato	  = (int32_t)(std::sin(angle) * 128.0);

			if(_speechRate >= 100) {
				_controlF0 += (int32_t)((vibrato * _vibratoDepth1) >> 16);
			} else {
				_controlF0 += (int32_t)((vibrato * _vibratoDepth2) >> 16);
			}

			// for flutter difference of 5 Hz and 3 Hz oscillators, ~0.5-1 Hz peak deviation
			_flutterPhaseA = (_flutterPhaseA + 419430) & 0x00FFFFFF;
			_flutterPhaseB = (_flutterPhaseB + 251659) & 0x00FFFFFF;
			{
				double phA = (double)_flutterPhaseA / 16777216.0 * 2.0 * M_PI;
				double phB = (double)_flutterPhaseB / 16777216.0 * 2.0 * M_PI;
				_controlF0 += (int32_t)((std::sin(phA) - std::sin(phB)) * 2.0);
			}

			// Final backstop smoother (alpha = 0.75, tau ~ 14ms).
			if(_f0SmoothPrime) {
				_f0Smooth      = _controlF0;
				_f0SmoothPrime = false;
			} else {
				_f0Smooth = (_f0Smooth * 3 + _controlF0) >> 2;
			}
			_controlF0 = _f0Smooth;
		} else {
			// Singing mode - portamento between notes
			if(_newSentence) {
				_portamentoAccum = (int64_t)_vpBaselinePitch << 16;
				_newSentence	 = false;
				_newPortaTarget	 = false;
			} else if(_newPortaTarget) {
				if(_portamentoStep > 0) {
					_portamentoAccum += _portamentoStep;
					if((_portamentoAccum >> 16) >= _vpBaselinePitch) {
						_portamentoAccum = (int64_t)_vpBaselinePitch << 16;
						_newPortaTarget	 = false;
					}
				} else if(_portamentoStep < 0) {
					_portamentoAccum += _portamentoStep;
					if((_portamentoAccum >> 16) < _vpBaselinePitch) {
						_portamentoAccum = (int64_t)_vpBaselinePitch << 16;
						_newPortaTarget	 = false;
					}
				} else if(_singing) {
					int64_t target = (int64_t)_vpBaselinePitch << 16;
					int64_t diff   = target - _portamentoAccum;
					_portamentoAccum += diff >> 2;
					if(diff > -0x10000L && diff < 0x10000L) {
						_portamentoAccum = target;
						_newPortaTarget	 = false;
					}
				} else {
					_portamentoAccum = (int64_t)_vpBaselinePitch << 16;
					_newPortaTarget	 = false;
				}
			}

			_controlF0 = (int32_t)(_portamentoAccum >> 16);

			_vibratoPhase1	  = (int32_t)((_vibratoPhase1 + _vibratoFreq) & 0xFFFFFF);
			double	phaseNorm = (double)_vibratoPhase1 / 16777216.0;
			double	angle	  = phaseNorm * 2.0 * M_PI;
			int32_t vibrato	  = (int32_t)(std::sin(angle) * 128.0);

			if(!_hzGlide && _musicalNoteActive) {
				int64_t depth = (_curPhonCtrlSinging & kLowVibrato) != 0 ? _vibratoDepth2 : _vibratoDepth1;
				_controlF0 += (int32_t)((vibrato * depth) >> 16);
			}
		}

		if(_controlF0 < 0) {
			_controlF0 = 0;
		}

		_curPitchBufTime++;
		_timeIntoPhonTarg++;
		_clauseFrame++;
	}

} // namespace KonTalk
