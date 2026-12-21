#include "../include/SpeechRenderer.hpp"
#include "../include/AudioProcessor.hpp"
#include "../include/stb_ds.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace {
	template <class T>
	T clamp11(T v, T lo, T hi) {
		return v < lo ? lo : v > hi ? hi
					    : v;
	}
} // namespace

namespace KonTalk {

	// Core: constructor, RenderStreaming, Render, SetPhonContext, GP, PF, PC, OvX, LogToLin

	SpeechRenderer::SpeechRenderer(const VoiceData& voice)
	    : _voice(voice) {
		for(int32_t i = 0; i < kNumOfBlocks; i++) {
			_cb[i]		       = ControlBlock{};
			_cb[i].ptrToTargetList = -1;
		}
		std::memset(_controlData, 0, sizeof(_controlData));
		std::memset(_diphEntries, 0, sizeof(_diphEntries));
		std::memset(_curKlattsch, 0, sizeof(_curKlattsch));
		std::memset(_klattschStep, 0, sizeof(_klattschStep));

		_male			    = (voice.VoiceType == 0);
		_envelopeListTable	    = _male ? Tables_MaleEnvelopeTable : Tables_FemaleEnvelopeTable;
		_locusTable		    = _male ? Tables_MaleLocusTable : Tables_FemaleLocusTable;
		_voiceAmplitudeVoicingTable = _male ? Tables_MaleAmplitudeVoicingVolumeTable
						    : Tables_FemaleAmplitudeVoicingVolumeTable;
		_voiceNoiseAmplitudeTable   = _male ? Tables_MaleNoiseAmplitudeTable : Tables_FemaleNoiseAmplitudeTable;
		_nasalTargFreq		    = voice.NasalTarg;
		_nasalBaseFreq		    = voice.NasalBase;
		_locusOffset		    = voice.Locus;
		_voiceBWgain1		    = (voice.BwGain1 << 16) / 100;
		_voiceBWgain2		    = (voice.BwGain2 << 16) / 100;
		_voiceBWgain3		    = (voice.BwGain3 << 16) / 100;
		_tractScale		    = voice.TractScale > 0 ? voice.TractScale : 1.0f;
		_voiceTremDepth		    = (uint8_t)clamp11<int32_t>(voice.TremoloDepth, 0, 100);
		_voiceTremRate		    = (uint8_t)clamp11<int32_t>(voice.TremoloRate, 0, 200);
		_voiceOnsetHardness	    = clamp11<int32_t>(voice.OnsetHardness, 0, 100);
		// Seed tremolo state so it is active from the very first frame
		_curKlattsch[kTremDIdx] = _voiceTremDepth << 16;
		_curKlattsch[kTremRIdx] = _voiceTremRate << 16;
	}

	void SpeechRenderer::RenderStreaming(const ClausePlan& plan, std::function<void(const Frame&)> callback) {
		_plan		   = &plan;
		_transRateScaleQ16 = RateLin_EventScaleQ16(_plan->Pitch.SpeechRate);
		// only above the normal rate  so slower speech renders without compensation
		_vowCoreFrames	 = (_plan->Pitch.SpeechRate > RateLin_kNormalRate) ? kMinVowelCoreFrames : 0;
		_curPhonBufIndex = 0;
		_durDoneInPhon	 = 0;
		_startingNewPhon = true;

		// Seed curP_END_Targ from the first phoneme so envelope ramps have a prior target
		if(_bigBang) {
			_bigBang = false;
			SetPhonContext(0);
			for(_curBlockIndex = 0; _curBlockIndex < kNumOfBlocks; _curBlockIndex++) {
				_cb[_curBlockIndex].curP_END_Targ = (int16_t)GetFirstTarget(0);
			}
		}

		PitchInterpolatorState pitchInterp;
		PitchInterpolator_Init(&pitchInterp, &plan);
		int32_t		  totalFrames = 0;
		for(int32_t i = 0; i < plan.PhonBufInIndex; i++) {
			totalFrames += plan.DurBuf[i];
		}

		for(int32_t i = 0; i < totalFrames; i++) {
			if(_durDoneInPhon >= _plan->DurBuf[_curPhonBufIndex]) {
				_curPhonBufIndex++;
				_durDoneInPhon	 = 0;
				_startingNewPhon = true;
			}
			if(_startingNewPhon) {
				// voicing and F1 of the preceding sound, used by tap and trill
				_tapOpenAv = _controlData[kAV];
				_tapOpenF1 = _controlData[kF1];
				InitCtrlsForNewPhon();
				PitchInterpolator_DoNote(&pitchInterp, _curPhonBufIndex);
				_startingNewPhon = false;
			}

			int16_t f0 = PitchInterpolator_Step(&pitchInterp);
			InterpolateControls();
			if(_curPhon == _ES_R_ && _tapOpenAv - 10 > _controlData[kAV]) {
				// tap is a partial contact, voicing dips about 10 dB but never stops
				_controlData[kAV] = _tapOpenAv - 10;
			}
			if(_curPhon == _ES_R_ && (_nextPhonFlags & kVowelF) == 0) {
				// tap before a consonant is a firm 15 ms contact then a brief voiced release
				if(_durDoneInPhon * kFrameTime < 15) {
					_controlData[kAV] = _tapOpenAv - 18;
				} else {
					_controlData[kAV] = _tapOpenAv - 6;
					_controlData[kF1] = (_controlData[kF1] + _tapOpenF1) / 2;
				}
			}
			if(_curPhon == _ES_RR_ && _durDoneInPhon * kFrameTime % 40 >= 20 && _tapOpenAv > _controlData[kAV]) {
				// trill alternates 20 ms contacts with 20 ms voiced openings
				_controlData[kAV] = _tapOpenAv - 2;
				_controlData[kF1] = _tapOpenF1;
			}
			callback(SaveFrame(f0));

			_durDoneInPhon++;
		}
		PitchInterpolator_Free(&pitchInterp);
	}

	std::vector<Frame> SpeechRenderer::Render(const ClausePlan& plan) {
		std::vector<Frame> frames;
		RenderStreaming(plan, [&](const Frame& f) {
			frames.push_back(f);
		});
		return frames;
	}

	void SpeechRenderer::SetPhonContext(int32_t index) {
		_curPhon	= GP(index);
		_curPhonFlags	= PF(_curPhon);
		_curPhonCtrl	= PC(index);
		_nextPhon	= GP(index + 1);
		_nextPhonFlags	= PF(_nextPhon);
		_nextPhonCtrl	= PC(index + 1);
		_prevPhon	= GP(index - 1);
		_prevPhonFlags	= PF(_prevPhon);
		_prevPhonCtrl	= PC(index - 1);
		_prev2Phon	= GP(index - 2);
		_prev2PhonFlags = PF(_prev2Phon);
		_prev2PhonCtrl	= PC(index - 2);
		_curPhonDur	= (index >= 0 && index < (int32_t)arrlenu(_plan->DurBuf)) ? _plan->DurBuf[index] : 0;
		_nextPhonDur	= (index + 1 < (int32_t)arrlenu(_plan->DurBuf)) ? _plan->DurBuf[index + 1] : 0;
	}

	// Pause long enough to inhale, a missing pause (end of input) counts as one
	bool SpeechRenderer::IsBreathPause(int32_t pauseFrames) {
		return pauseFrames <= 0 || pauseFrames * kFrameTime >= kBreathPauseMs;
	}

	// Safe phoneme buffer access; returns SIL for out-of-range indices
	int32_t SpeechRenderer::GP(int32_t i) const {
		if(i >= 0 && i < (int32_t)arrlenu(_plan->PhonBuf)) {
			return _plan->PhonBuf[i];
		}
		return _SIL_;
	}

	// Phoneme feature flags; returns 0 for out-of-range phoneme indices
	uint32_t SpeechRenderer::PF(int32_t p) const {
		return p >= 0 ? Tables_GetFeatureFlags(p) : 0u;
	}

	// Phoneme control field; returns 0 for out-of-range indices
	int32_t SpeechRenderer::PC(int32_t i) const {
		if(i >= 0 && i < (int32_t)arrlenu(_plan->PhonCtrlBuf)) {
			return (int32_t)_plan->PhonCtrlBuf[i];
		}
		return 0;
	}

	// One-over-x from reciprocal table for small x, or computed directly for large x
	int32_t SpeechRenderer::OvX(int32_t x) const {
		if(x <= 0) {
			return 0;
		}
		if(x < ReciprocalTableSize) {
			return (int32_t)Tables_ReciprocalTable[x];
		}
		return (int32_t)(65536L / x);
	}

	// Converts 6-bit log-domain amplitude (Klatt 1980) to a linear multiplier via lookup.
	/*static*/ int16_t SpeechRenderer::LogToLin(int16_t v) {
		if(v > 63) {
			v = 63;
		}
		if(v < 0) {
			return 0;
		}
		return Tables_LogarithmicToLinearTable[v >> 1];
	}

	// Frame assembly: InsertBurst, InterpolateControls, SaveFrame

	// Inserts burst and aspiration events at plosive boundaries.
	//
	// During a plosive closure, amplitude control blocks (Ap2 through AB) are held at
	// zero until the burst onset, modeling the silent closure interval visible in
	// spectrograms of stop consonants. Liberman, Delattre, Cooper & Gerstman (1954)
	// showed that the burst of noise following the closure interval is an acoustic cue
	// for stop place (its frequency position separating bilabial, alveolar, and velar
	// stops), and that the silent interval before the vowel onset is essential to the
	// stop percept.
	//
	// After a voiceless stop release into a sonorant, aspiration noise (AF) and an AV
	// delay model the aspirated release. Lisker & Abramson (1964) established voice-
	// onset time (VOT) as the interval between stop release and the onset of periodic
	// voicing; this is the primary acoustic dimension separating voiced from voiceless
	// stops in English and cross-linguistically. English prevocalic voiceless stops
	// have VOT values of approximately 40-80 ms, with the exact value depending on
	// place of articulation and the following vowel. Klatt (1975) measured VOT in
	// word-initial consonant clusters and found that:
	//   (1) VOT is longer before sonorant consonants and high vowels than before mid
	//       and low vowels.
	//   (2) Aspiration is strongly reduced in /s/-stop clusters: the VOT for /sp-/,
	//       /st-/, and /sk-/ is near zero because the /s/ provides the frication burst
	//       and the stop is released into the sonorant without a separate aspiration
	//       interval.
	//   (3) The remaining aspiration duration after the frication burst is
	//       approximately constant across place for comparable environments.
	// These findings motivate the cluster-context check (_prev2Phon == _S_) that
	// sharply reduces VOT when a voiceless stop follows /s/, and the front-vowel
	// AF amplitude difference (front vowels receive a 6 dB lower aspirate level
	// because the high F2 requires less noise excitation to be perceptually salient).
	//
	// Bandwidth widening of BW1 and BW2 during the aspirated interval reflects the
	// spread-glottis configuration: with the arytenoids abducted, glottal damping
	// increases and formant bandwidths rise. Klatt & Klatt (1990) describe aspiration
	// noise as generated at the glottis and replacing higher harmonic energy; wider
	// bandwidths are the passive correlate of this source change.
	void SpeechRenderer::InsertBurst() {
		if((_curPhonFlags & kPlosiveF) != 0) {
			int32_t burstDur = Tables_BurstDurationTable[Tables_Analog(_curPhon)] / kFrameTime;
			if(_curPhon == _G_) {
				// a weak burst loses the place cue, G reads as B or D
				for(int32_t i = kAp2; i <= kAB; i++) {
					if(_cb[i].curP_START_Targ > 0) {
						_cb[i].curP_START_Targ += kBurstBoost;
						_cb[i].curP_END_Targ += kBurstBoost;
					}
				}
			}
			// Shrink the fixed burst toward the linear tempo at high rates.
			if(_transRateScaleQ16 != 65536) {
				burstDur = (int32_t)(((int64_t)burstDur * _transRateScaleQ16) >> 16);
				if(burstDur < 1) burstDur = 1;
			}
			if((_curPhonFlags & kStopF) != 0 && (_curPhonFlags & kVoicedF) == 0) {
				if((_nextPhonFlags & kNasalF) != 0) {
					burstDur = (_nextPhonCtrl & kPrimOrEmphStress) != 0 ? 0 : burstDur >> 1;
				} else if((_nextPhonFlags & kStopF) != 0 && (_nextPhonCtrl & kPrimOrEmphStress) != 0) {
					// half burst before a stressed stop, full burst otherwise
					burstDur >>= 1;
				}
			} else if((_curPhonFlags & kStopF) != 0 && (_nextPhonFlags & kStopF) != 0) {
				// voiced stop before a stop is unreleased, its burst would mask the next release
				burstDur = 0;
			}
			int32_t closureDur = _curPhonDur - burstDur;
			if((_curPhonFlags & kAffricateF) != 0) {
				if(closureDur > 60 / kFrameTime) {
					closureDur = 60 / kFrameTime;
				}
			}
			for(int32_t i = kAp2; i <= kAB; i++) {
				_cb[i].onset_END_TIME = closureDur;
				_cb[i].onset_VAL      = 0;
				_cb[i].TAIL_START_time = _curPhonDur;
				_cb[i].TAIL_offs       = 0;
				_cb[i].TAIL_step       = 0;
			}
			// AF silent through the closure
			_cb[kAF].onset_END_TIME = closureDur;
			_cb[kAF].onset_VAL      = 0;
			_cb[kAF].curP_START_Targ = (int16_t)kReleaseFrication;
			_cb[kAF].TAIL_START_time = _curPhonDur;
			_cb[kAF].TAIL_offs       = 0;
			_cb[kAF].TAIL_step       = 0;

			if((_curPhonFlags & kAffricateF) != 0) {
				// Abrupt onset, flat to 35% (60% voiced), linear decay to zero at the boundary
				// voiced frication runs on into the vowel onset where its voicing takes over
				int32_t fricFrames = _curPhonDur - closureDur;
				int32_t holdFrames = (fricFrames * ((_curPhonFlags & kVoicedF) != 0 ? 60 : 35)) / 100;
				int32_t tailFrames = fricFrames - holdFrames;
				if(tailFrames < 1) {
					tailFrames = 1;
				}
				// ending on 0 also stops the next phonemes head ramp re-igniting it
				for(int32_t i = kAp2; i <= kAB; i++) {
					ControlBlock& cb   = _cb[i];
					int32_t	      lvl  = cb.curP_START_Targ;
					cb.TAIL_START_time = closureDur + holdFrames;
					cb.TAIL_offs	   = 0;
					cb.TAIL_step	   = -(((lvl << kStepSizeRes) + tailFrames - 1) / tailFrames);
					cb.curP_END_Targ   = 0;
				}
				_cb[kAF].TAIL_START_time = closureDur + holdFrames;
				_cb[kAF].TAIL_offs	 = 0;
				_cb[kAF].TAIL_step	 = -(((kReleaseFrication << kStepSizeRes) + tailFrames - 1) / tailFrames);
				_cb[kAF].curP_END_Targ	 = 0;
				if((_curPhonFlags & kVoicedF) != 0) {
					// voice bar through the closure, voicing proper resumes with the frication
					_cb[kAV].onset_END_TIME = closureDur;
					_cb[kAV].onset_VAL	= Tables_GetAmplitudeVoicing(_male, _D_);
				}
			}
		}

		if(_prevPhon == _G_ && (_curPhonFlags & kLiqGlideF) != 0) {
			// voicing lags the G release, without the gap glue reads as blue
			_cb[kAV].onset_VAL = 0;
			_cb[kAF].onset_VAL = (int16_t)kGReleaseLevel;
			_cb[kAV].onset_END_TIME = _cb[kAF].onset_END_TIME = std::min(kGReleaseLagMs / kFrameTime, _curPhonDur >> 1);
		}

		if((_prevPhonFlags & kStopF) != 0 && (_prevPhonFlags & kVoicedF) == 0 && (_curPhonFlags & kSonorant1F) != 0) {
			// Aspirated release from a preceding voiceless stop into this sonorant.
			// Lisker & Abramson (1964) isolated words give /p/ 58 /t/ 70 /k/ 80 ms. Connected
			// speech runs shorter, so these use ~48 ms instead.
			// Front vowels use a lower AF amplitude because the high-frequency spectral
			// tilt of the front vocal tract already emphasizes the aspiration region.
			int32_t rel;
			if((_prevPhonFlags & kLabialF) != 0) {
				rel = 45 / kFrameTime;
			} else if((_prevPhonFlags & kVelar) != 0) {
				rel = 52 / kFrameTime;
			} else {
				rel = 48 / kFrameTime;
			}
			_cb[kAV].onset_VAL = 0;
			// audible aspiration noise through the VOT window, a near silent gap loses the place cue
			_cb[kAF].onset_VAL = (int16_t)kAspirationLevel;
			if((_curPhonFlags & kVowelF) == 0) {
				// Non-vowel sonorant context: Lisker & Abramson measured VOT before vowels;
				// Klatt (1975) found longer VOT before sonorant consonants, but the absolute
				// values are not tabulated by place, so the window is reset and extended below.
				rel = 25 / kFrameTime;
				_cb[kAF].onset_VAL -= 3;
			}
			if((_curPhonFlags & kLiqGlideF) != 0 || _curPhon == _ER_) {
				_cb[kAF].onset_VAL += 3;
			}
			// /s/-stop cluster: Klatt (1975) Table 1 cluster VOT by stop place of articulation.
			// The /s/ frication serves as the burst, reducing the post-release aspiration window.
			// /sp/ 12ms  /st/ 23ms  /sk/ 30ms
			// Function-word /s/ (syllable type 0) receives the full reduction;
			// content-word /s/ retains some aspiration after the stop.
			if(_prev2Phon == _S_) {
				if((_prev2PhonCtrl & kSyllableTypeField) == 0) {
					if((_prevPhonFlags & kLabialF) != 0) {
						rel = 12 / kFrameTime;
					} else if((_prevPhonFlags & kVelar) != 0) {
						rel = 30 / kFrameTime;
					} else {
						rel = 23 / kFrameTime;
					}
				}
			} else if((_curPhonFlags & kVowelF) == 0) {
				rel += 60 / kFrameTime;
			}
			if((_curPhonCtrl & kBoundryTypeField) != 0) {
				// word-final stop into the next word is unaspirated
				rel = 10 / kFrameTime;
			} else if((_curPhonFlags & kVowelF) != 0 && (_curPhonCtrl & kPrimOrEmphStress) == 0) {
				// unstressed vowels get half the VOT
				rel >>= 1;
			}
			// Shrink the fixed aspiration/VOT window toward the linear tempo at high
			// rates, unless a full plosive release already forced rel below.
			if(_transRateScaleQ16 != 65536 && (_curPhonCtrl & kPlosive_Release) == 0) {
				rel = (int32_t)(((int64_t)rel * _transRateScaleQ16) >> 16);
				if(rel < 1) rel = 1;
			}
			if(rel >= _curPhonDur) {
				rel = _curPhonDur - 1;
			}
			if(rel > (_curPhonDur >> 1) && (_curPhonFlags & kVowelF) != 0) {
				rel = _curPhonDur >> 1;
			}
			if(_prevPhon >= _ES_AA_) {
				// Spanish voiceless stops are unaspirated, VOT /p/ 4 /t/ 9 /k/ 29 ms [Lisker & Abramson 1964]
				rel = ((_prevPhonFlags & kLabialF) != 0 ? 4 : (_prevPhonFlags & kVelar) != 0 ? 29 : 9) / kFrameTime;
				if(rel < 1) rel = 1;
			}
			if((_curPhonCtrl & kPlosive_Release) != 0) {
				rel		   = _curPhonDur;
				_cb[kAF].onset_VAL = 0;
			}
			_cb[kAV].onset_END_TIME = _cb[kAF].onset_END_TIME = _cb[kBW1].onset_END_TIME = _cb[kBW2].onset_END_TIME = rel;
			// Bandwidth widening during aspiration: spread-glottis coupling raises
			// formant damping (Klatt & Klatt 1990). BW1 receives the larger increase
			// because F1 is most sensitive to subglottal coupling changes.
			_cb[kBW1].onset_VAL = (int16_t)(_cb[kBW1].curP_START_Targ + 250);
			_cb[kBW2].onset_VAL = (int16_t)(_cb[kBW2].curP_START_Targ + 70);
		}
	}

	// Steps the 15 control blocks forward by one frame, applying HEAD and TAIL ramps
	// and diphthong trajectory stepping.
	//
	// Frequency blocks (F1-FNZ) sum the diphthong step, HEAD ramp, and TAIL ramp
	// offsets in the accumulator before a single final shift, preserving fixed-point
	// accuracy. Amplitude blocks (AV-AB) apply HEAD and TAIL independently, then
	// overlay the onset_VAL burst or aspiration window if still active.
	void SpeechRenderer::InterpolateControls() {
		// Advance Klattsch parameters by one linear step
		for(int32_t i = 0; i < 7; i++) {
			_curKlattsch[i] += _klattschStep[i];
		}

		// Frequency and FNZ blocks: combined offset accumulator, shifted at end
		for(int32_t i = kF1; i <= kFNZ; i++) {
			ControlBlock& cb = _cb[i];
			if(cb.ptrToTargetList >= 0 && _durDoneInPhon > cb.curTarget_TIME) {
				int32_t p	   = cb.ptrToTargetList;
				cb.curTarget_TIME  = _diphEntries[p++];
				cb.curTarget_STEP  = _diphEntries[p++];
				cb.ptrToTargetList = p;
				cb.curP_START_Targ += (int16_t)(cb.curTarget_OFFS >> kStepSizeRes);
				cb.curTarget_OFFS = 0;
			}
			cb.curTarget_OFFS += cb.curTarget_STEP;

			int32_t offset = cb.curTarget_OFFS + cb.HEAD_offs;
			if(cb.HEAD_offs != 0) {
				cb.HEAD_offs -= cb.HEAD_step;
			}
			if(_durDoneInPhon >= cb.TAIL_START_time) {
				offset += cb.TAIL_offs;
				cb.TAIL_offs += cb.TAIL_step;
			}

			_controlData[i] = (int16_t)(cb.curP_START_Targ + (offset >> kStepSizeRes));
		}

		// Amplitude blocks: HEAD and TAIL applied independently
		for(int32_t i = kAV; i <= kAB; i++) {
			ControlBlock& cb  = _cb[i];
			int32_t	      val = cb.curP_START_Targ + (cb.HEAD_offs >> kStepSizeRes);
			if(cb.HEAD_offs != 0) {
				cb.HEAD_offs -= cb.HEAD_step;
			}
			if(_durDoneInPhon >= cb.TAIL_START_time) {
				val += cb.TAIL_offs >> kStepSizeRes;
				cb.TAIL_offs += cb.TAIL_step;
			}
			if(i == kAV && val > 0 && (_avOffs || _avDrop)) {
				val += _avOffs - (_avDrop * _durDoneInPhon) / (_curPhonDur > 0 ? _curPhonDur : 1);
			}
			_controlData[i] = (int16_t)val;

			// Override with burst/aspiration value during the onset window
			if(cb.onset_END_TIME > 0) {
				if(_durDoneInPhon < cb.onset_END_TIME) {
					_controlData[i] = cb.onset_VAL;
				} else if(i >= kAp2 && _durDoneInPhon == cb.onset_END_TIME + 1 && _controlData[i] > 10) {
					_controlData[i] -= 10;
				}
			}
		}
	}

	// Assembles one output Frame from the current control block values and Klattsch state.
	//
	// Formant frequencies are scaled by TractScale to shift the resonator pattern for
	// different vocal tract lengths. Klatt (1980) describes the cascade/parallel
	// synthesizer architecture in which formant frequencies are independent control
	// parameters; scaling all three formants by a constant factor approximates the
	// effect of a shorter or longer vocal tract while preserving inter-formant
	// relationships. Minimum inter-formant separations (F2-F1 >= 200 Hz,
	// F3-F2 >= 300 Hz) prevent resonator crossing and the spectral artifacts that
	// result from pole-zero near-cancellations.
	//
	// Bandwidths are gain-scaled per voice. Klatt & Klatt (1990) show that formant
	// bandwidths vary with voice type: breathier voices have wider bandwidths due to
	// increased subglottal coupling and open-quotient source characteristics.
	//
	// Amplitude parameters are converted from log to linear scale (LogToLin), matching
	// the Klatt (1980) convention where amplitude parameters are specified in a
	// compressed decibel-like range and the synthesizer expects linear multipliers.
	Frame SpeechRenderer::SaveFrame(int16_t f0) {
		Frame f;
		Frame_Init(&f);
		f.F0 = f0;

		int16_t curF1 = (int16_t)(_controlData[kF1] * _tractScale);
		int16_t curF2 = (int16_t)(_controlData[kF2] * _tractScale);
		int16_t curF3 = (int16_t)(_controlData[kF3] * _tractScale);

		while(curF2 - curF1 < 200) {
			curF1 -= 10;
		}
		// rhotics bring F3 to within ~300 Hz of F2
		while(curF3 - curF2 < kMinF3F2Separation) {
			curF3 += 10;
		}

		f.F1	   = Frame_HzToPitch(curF1);
		f.F2	   = Frame_HzToPitch(curF2);
		f.F3	   = Frame_HzToPitch(curF3);
		f.Bw1	   = (int16_t)((_controlData[kBW1] * _voiceBWgain1) >> 16);
		f.Bw2	   = (int16_t)((_controlData[kBW2] * _voiceBWgain2) >> 16);
		f.Bw3	   = (int16_t)((_controlData[kBW3] * _voiceBWgain3) >> 16);
		f.FNZ	   = Frame_HzToPitch((int16_t)(_controlData[kFNZ] * _tractScale));
		f.Av	   = (int16_t)(LogToLin(_controlData[kAV]) * _tractScale);
		f.Af	   = LogToLin(_controlData[kAF]);
		f.A2	   = LogToLin(_controlData[kAp2]);
		f.A3	   = LogToLin(_controlData[kAp3]);
		f.A4	   = LogToLin(_controlData[kAp4]);
		f.A5	   = LogToLin(_controlData[kAp5]);
		f.A6	   = LogToLin(_controlData[kAp6]);
		f.AB	   = LogToLin(_controlData[kAB]);
		f.PhonEdge = (int16_t)(_durDoneInPhon == 0 ? 1 : 0);
		f.Phon	   = _curPhon;

		f.Aspiration = (uint8_t)(_curKlattsch[kAspIdx] >> 16);
		f.Tilt	     = (uint8_t)(_curKlattsch[kTiltIdx] >> 16);
		f.Effort     = (uint8_t)(_curKlattsch[kEffIdx] >> 16);
		f.VibDepth   = (uint8_t)(_curKlattsch[kVibDIdx] >> 16);
		f.VibRate    = (uint8_t)(_curKlattsch[kVibRIdx] >> 16);
		f.TremDepth  = (uint8_t)(_curKlattsch[kTremDIdx] >> 16);
		f.TremRate   = (uint8_t)(_curKlattsch[kTremRIdx] >> 16);
		f.Singing    = (_plan && _plan->Pitch.Singing != 0) ? 1 : 0;

		// Pressure decays 0.3 dB/s of level while speaking. A pause long enough to inhale refills it, a shorter one
		// lets the speaker rebuild it to 97%. It is released over the last 150 ms before a breath pause, down to 36%
		// (Strik and Boves 1995), only to 80% before a shorter one, and stays released through the pause.
		if(_curPhon == _SIL_) {
			_breath = IsBreathPause(_curPhonDur) ? 1.0f : std::max(_breath, 0.97f);
		} else {
			_breath *= 0.99990f;
		}
		int32_t left	= (_curPhonDur - _durDoneInPhon) * kFrameTime;
		float	depth	= IsBreathPause(_curPhon == _SIL_ ? _curPhonDur : _nextPhonDur) ? 0.64f : 0.2f;
		float	release = _curPhon == _SIL_ ? 1.0f - depth : (_nextPhon == _SIL_ && left < 150) ? 1.0f - depth * (1.0f - left / 150.0f) : 1.0f;
		// stressed vowels get a 4% pressure pulse, rising and falling over about 30 ms
		bool stressedVowel = (_curPhonFlags & kVowelF) != 0 && (_curPhonCtrl & kStressField) != 0;
		_pulse += ((stressedVowel ? 0.04f : 0.0f) - _pulse) * 0.15f;
		f.Drive		= (uint8_t)std::min(255.0f, 100.0f * _breath * release * (1.0f + _pulse) + 0.5f);

		return f;
	}

	// Formant locus: GetLocus

	// Computes the formant transition target (_transLevel) and duration (_transTime)
	// for consonant-vowel or vowel-consonant boundaries using acoustic locus theory.
	//
	// Locus theory (Liberman, Delattre, Cooper & Gerstman 1954) proposes that each
	// consonant has a characteristic frequency, the locus, toward which adjacent vowel
	// formants appear to transition. The transition reflects the articulatory movement
	// from the consonant's fixed place of production to the vowel position, and its
	// direction and extent are the primary perceptual cues for stop and nasal place.
	//
	// Delattre, Liberman & Cooper (1955) determined specific second-formant loci from
	// synthetic speech experiments. The best b/p/m was heard with F2 near 720 Hz,
	// the best d/t/n near 1800 Hz, and the best g/k near 3000 Hz for front vowels
	// (with an abrupt shift to lower values before back vowels). The F1 locus is near
	// or below 240 Hz for all stop places; the first formant locus is the same for
	// b, d, and g, suggesting it is tied to manner rather than place. Crucially,
	// Delattre et al. (1955) showed that the transition cannot begin at the locus and
	// travel all the way to the vowel steady state; the voiced portion begins partway
	// through, so the transition "points to" the locus without originating there. The
	// best results in synthesis require a silent interval of approximately half the
	// total locus-to-nucleus span before the voiced transition begins.
	//
	// Locus equations (Sussman, McCaffrey & Matthews 1991) formalize this relationship
	// as a linear regression of F2 transition onset against F2 vowel nucleus frequency.
	// For each place of articulation the regression has a distinct slope and y-intercept
	// that are invariant across vowel contexts, yielding near-perfect discrimination of
	// stop place from the locus equation parameters alone. The percentage interpolation
	// used here (lFreq + lPcnt/100 * (v1Targ - lFreq)) is a linearized approximation
	// of the same relationship: lPcnt = 0 places the onset at the bare locus frequency,
	// lPcnt = 100 places it at the vowel nucleus, and intermediate values correspond to
	// points along the regression line between the two.
	//
	// Only applies to frequency blocks (F1, F2, F3). If the consonant or vowel rank
	// lookup fails the transition values are left unchanged.
	//
	// iCons: phoneme buffer index of the consonant
	// iVowel: phoneme buffer index of the adjacent vowel
	// bType: C_V_type (consonant precedes vowel) or V_C_type (vowel precedes consonant)
	void SpeechRenderer::GetLocus(int32_t iCons, int32_t iVowel, int32_t bType) {
		if(_curBlockIndex < kF1 || _curBlockIndex > kF3) {
			return;
		}

		int32_t cons = GP(iCons);
		int32_t vow  = GP(iVowel);
		int32_t vowRank, consRank;

		if(bType == C_V_type) {
			vowRank	 = Tables_GetForwardRank(vow);
			consRank = Tables_GetBackwardRank(cons);
		} else {
			vowRank	 = Tables_GetBackwardRank(vow);
			consRank = Tables_GetForwardRank(cons);
		}

		// Only apply locus adjustment when the adjacent segment is a consonant at a
		// known place of articulation and the current segment is a vowel-like sound
		if(consRank != kConsonantR || vowRank == kConsonantR) {
			return;
		}

		// Portuguese and Spanish consonants share the transitions of the English ones at the same place
		if(cons == _ES_GAMMA_) {
			cons = _G_;
		}
		cons = Tables_Analog(cons);
		if(cons == _PT_DX_) {
			cons = _DX_;
		} else if(cons == _PT_KH_) {
			cons = _K_;
		}
		if(cons < 0 || cons >= Tables_kFrontLocusTableLength) {
			return;
		}

		uint32_t vf  = PF(vow);
		uint32_t cf  = PF(cons);
		bool	 f2y = (vf & kYGlideStartF) != 0;

		int32_t v1Targ = (bType == C_V_type) ? GetFirstTarget(iVowel) : GetLastTarget(iVowel);

		// Select locus table entry based on vowel height/backness category.
		// Delattre et al. (1955) found that the g/k locus is well-defined only for
		// front vowels; for back vowels the locus relationship breaks down, so separate
		// front, middle, and back entries capture this place-vowel interaction.
		int32_t lociIdx;
		if(vowRank == kFrontR) {
			lociIdx = Tables_FrontLocusTable[cons];
		} else if(vowRank == kMiddleR) {
			lociIdx = Tables_MiddleLocusTable[cons];
		} else {
			lociIdx = Tables_BackLocusTable[cons];
		}

		if(lociIdx == kNoValue) {
			return;
		}

		// Each entry occupies two consecutive slots per formant: [F1, F2, F3] x 3 fields
		lociIdx	      = (lociIdx >> 1) + (_curBlockIndex - kF1) * 3;
		int32_t lFreq = _locusTable[lociIdx++] + _locusOffset;
		int32_t lPcnt = _locusTable[lociIdx++];
		_transTime    = _locusTable[lociIdx] / kFrameTime;

		if(_curBlockIndex == kF2) {
			// Sussman, McCaffrey & Matthews (1991) Table I group means, N=20 speakers:
			//   F2_onset = slope * F2_nucleus + intercept  (all in Hz)
			//   Labial:   slope=0.89  intercept=99 Hz   (slopeQ15=29163)
			//   Alveolar: slope=0.42  intercept=1211 Hz (slopeQ15=13763)
			//   Velar:    slope=0.71  intercept=792 Hz  (slopeQ15=23266)
			int32_t slopeQ15, intercept;
			if((cf & kLabialF) != 0) {
				slopeQ15  = 29163;
				intercept = 99 + _locusOffset;
				// Lehiste & Peterson (1961) Table III: labials ~5.1 cs
				_transTime = 55 / kFrameTime;
			} else if((cf & kVelar) != 0) {
				slopeQ15  = 23266;
				intercept = 792 + _locusOffset;
				if(vowRank != kFrontR) {
					intercept -= 200;
				}
				// Lehiste & Peterson (1961) Table III: velars ~7.8-8.8 cs
				_transTime = 80 / kFrameTime;
			} else if((cf & kDentalF) != 0) {
				// Dentals: the alveolar equation gives a glide-like /j/ onset
				slopeQ15   = 19661;
				intercept  = 700 + _locusOffset;
				_transTime = 70 / kFrameTime;
			} else {
				slopeQ15  = 13763;
				intercept = 1211 + _locusOffset;
				// Lehiste & Peterson (1961) Table III: alveolars ~6.8-7.9 cs
				_transTime = 70 / kFrameTime;
			}
			_transLevel = ((slopeQ15 * v1Targ) >> 15) + intercept;
			if((cf & kLabialF) == 0 && (cf & (kNasalF | kVelar)) != (kNasalF | kVelar)) {
				// connected speech undershoots citation loci, reaching ~45% of the deviation
				_transLevel = v1Targ + ((_transLevel - v1Targ) * 45) / 100;
			}
			// Nasals: velum opening is gradual; Lehiste & Peterson (1961) Table III
			// shows 4-5 cs for nasals vs. 3-4 cs for labial stops at the same place.
			if((cf & kNasalF) != 0) {
				_transTime += _transTime >> 2;
			}
			return;
		}

		// F1 and F3: table-based locus interpolation (Delattre, Liberman & Cooper 1955).
		// Sussman et al. (1991) found F3 locus equations unreliable across vowel contexts,
		// so the table approach is retained for F1 and F3.
		if((cf & kNasalF) == 0 && !f2y) {
			// Oral stops have faster onsets than nasals (Lehiste & Peterson 1961 Table III)
			_transTime -= _transTime >> 2;
		}

		// Rounded vowels in dental/palatal context: rounding shifts the front cavity
		// resonances and partially decouples the F3 trajectory from the constriction locus.
		if(vowRank == kRoundR && _curBlockIndex != kF1 && (cf & (kDentalF | kPalatalF)) != 0) {
			lPcnt = (lPcnt >> 1) + 50;
		}

		_transLevel = lFreq + (lPcnt * (v1Targ - lFreq)) / 100;
		if(bType != C_V_type && (cf & kNasalF) != 0 && _curBlockIndex == kF1) {
			// the velum lowers during the vowel, nasal coupling keeps F1 up until the closure
			_transLevel = (_transLevel + 3 * v1Targ) >> 2;
		}
	}

	// Phoneme targets: FillPhonTargets, GetTargetRaw, GetFirstTarget, GetLastTarget,
	// GetVoiceFormantValue, GetDiphthongs, ScalePrcnt, AdjustColored

	// Initializes per-phoneme duration ratios used to scale transition times.
	//
	// The ratio of actual duration to canonical maximum duration is a key factor in
	// vowel reduction: shorter (unstressed) phonemes undershoot their formant targets
	// because the articulators do not have time to fully reach them.
	void SpeechRenderer::FillPhonTargets() {
		for(int32_t i = 0; i < kNumOfBlocks; i++) {
			_cb[i].onset_END_TIME = 0;
		}
		_nextDiphEntryIdx = 0;

		if((_curPhonFlags & kPlosFricF) != 0 || _curPhon == _SIL_) {
			return;
		}

		int32_t maxDur = Tables_GetMaximumDuration(_curPhon) / kFrameTime;
		_curPhonMaxDur = maxDur > 0 ? maxDur : 1;

		// 16.16 fixed-point ratio of actual duration to canonical max duration.
		// Used to scale head/tail ramp times so stressed vowels get longer transitions
		// and unstressed (short) ones get proportionally shorter ones.
		_curPhonPctOfMaxDur  = ((int64_t)_curPhonDur << 16) / _curPhonMaxDur;
		_curPhonPctOfMaxDur1 = (_curPhonPctOfMaxDur >> 1) + kOneHalf;
		_curPhonPctOfMaxDur2 = _curPhonPctOfMaxDur1 - (10L * k1pct);
	}

	// Returns the raw table value for the current block at the given phoneme index.
	// Values >= 0 are direct Hz targets; kNoValue (-1) means no target for this phoneme;
	// values < kNoValue are diphthong envelope indices encoded as negative offsets.
	int16_t SpeechRenderer::GetTargetRaw(int32_t index) {
		int32_t	 bt   = Tables_ControlBlockTypeTable[_curBlockIndex];
		int32_t	 cur  = GP(index);
		uint32_t cf   = PF(cur);
		int32_t	 ctrl = PC(index);
		int32_t	 next = GP(index + 1);
		uint32_t nf   = PF(next);
		int32_t	 prev = GP(index - 1);
		uint32_t pf   = PF(prev);
		int16_t	 tv   = -1;

		if(bt == kFreqType || bt == kBWType) {
			tv = GetVoiceFormantValue(_curBlockIndex, cur);

			// Negative below kNoValue means diphthong envelope; return raw index
			if(tv < kNoValue) {
				return tv;
			}

			// No target for this phoneme: borrow from neighbors in priority order
			if(tv == kNoValue) {
				tv = GetVoiceFormantValue(_curBlockIndex, next);
				if(tv == kNoValue) {
					tv = GetVoiceFormantValue(_curBlockIndex, GP(index + 2));
					if(tv == kNoValue) {
						tv = GetVoiceFormantValue(_curBlockIndex, prev);
						if(tv < 0 && tv != kNoValue) {
							tv = _envelopeListTable[(tv & 0x7FFF) + 2];
						}
						if(tv == kNoValue) {
							tv = Tables_DefaultTargetFrequenciesTable[_curBlockIndex];
						}
					}
				}
				if(tv < kNoValue) {
					tv = _envelopeListTable[tv & 0x7FFF];
				}
				if(_curBlockIndex == kF1 && (cf & kPlosFricF) != 0 && (cf & kObstF) == 0 && (pf & kVowelF) != 0) {
					tv += 40;
				}
			}

			// stop before a liquid moves F2 and F3 halfway to the liquid
			if((cf & kStopF) != 0 && (nf & kLiqGlideF) != 0 && (_curBlockIndex == kF2 || _curBlockIndex == kF3)) {
				int16_t lv = GetVoiceFormantValue(_curBlockIndex, next);
				if(lv >= 0 && (cf & kVelar) != 0 && (next == _R_ || next == _W_) && _curBlockIndex == kF2) {
					// velar before R or W is rounded, the burst sits near its F2 instead of the front velar's
					tv = (int16_t)((tv + 3 * lv) >> 2);
				} else if(lv >= 0 && next == _R_ && _curBlockIndex == kF3 && (cf & kVelar) != 0) {
					// velars keep their own F3 into R, the falling F3 transition carries place
				} else if(lv >= 0) {
					tv = (int16_t)((tv + lv) >> 1);
				}
			}
			// velar stop before a back vowel is articulated further back, its F2 tracks the vowel
			if((cf & (kStopF | kVelar)) == (kStopF | kVelar) && _curBlockIndex == kF2 && (nf & kVowelF) != 0 &&
			   Tables_GetForwardRank(next) == kBackR) {
				int32_t vf = GetVoiceFormantValue(kF2, next);
				if(vf < kNoValue) {
					vf = _envelopeListTable[vf & 0x7FFF];
				}
				if(vf > 0 && vf != kNoValue && tv > vf + 400) {
					tv = (int16_t)(vf + 400);
				}
			}
			// N before a front vowel: the tongue body is already fronted, a rising F2 from the murmur reads as M
			if(cur == _N_ && _curBlockIndex == kF2 && (nf & kVowelF) != 0 && Tables_GetForwardRank(next) == kFrontR) {
				int32_t vf = GetVoiceFormantValue(kF2, next);
				if(vf < kNoValue) {
					vf = _envelopeListTable[vf & 0x7FFF];
				}
				if(vf > tv && vf != kNoValue) {
					tv = (int16_t)(tv + (vf - tv) / 3);
				}
			}
			// N/EN before non-front vowels: BW2 is wider due to nasal coupling
			if((cur == _N_ || cur == _EN_) && _curBlockIndex == kBW2 && Tables_GetForwardRank(next) != kFrontR) {
				tv += 60;
			}
			// Before/after a Y-glide, NG raises BW3 to full nasal bandwidth
			if((cur == _N_ || cur == _EN_ || cur == _NG_) && _curBlockIndex == kBW3 &&
			   ((nf & kYGlideStartF) != 0 || (pf & kYGlideEndF) != 0)) {
				tv = (int16_t)kMaxBandWidth;
			}
		} else if(bt == kFNZType) {
			tv = (int16_t)(((cf & kNasalF) != 0) ? _nasalTargFreq : _nasalBaseFreq);
			if((cf & kNasalVowelF) != 0) {
				// a nasal vowel couples the nasal cavity only partly, the zero moves part of the way
				tv = (int16_t)(_nasalBaseFreq + (_nasalTargFreq - _nasalBaseFreq) * kNasalVowelPct / 100);
			}
		} else if(bt == kSourceAmpType) {
			if(_curBlockIndex == kAV) {
				tv = Tables_GetAmplitudeVoicing(_male, cur);
				// nasal murmur sits well below the vowels. the
				// pause final nasals ("-ing.") hold their target level for their whole length, so they take a lighter cut, as does syllabic EN.
				if((ctrl & kJapaneseMora) == 0) {
					if(cur >= _M_ && cur <= _NG_) {
						tv -= (next == _SIL_) ? kFinalNasalVoicingCut : kNasalVoicingCut;
					} else if(cur == _EN_) {
						tv -= kSyllabicNasalVoicingCut;
					}
				}
				if(cur == _DH_ && (pf & (kStopF | kAffricateF)) != 0) {
					// DH out of a stop closure is weakly voiced, a strong murmur reads as a schwa
					tv -= 8;
				}
				if((ctrl & kPlosive_Release) != 0) {
					tv -= (int16_t)(((pf & kNasalF) != 0) ? 6 : 20);
					// final stop release is unvoiced
					if((pf & kStopF) != 0) {
						tv = 0;
					}
				}
				if((cf & kStopF) != 0 && (pf & kVoicedF) == 0) {
					tv = 0;
				}
				if(cur == _HH_ && (pf & kVoicedF) != 0 && (ctrl & kPrimOrEmphStress) == 0 && (ctrl & kJapaneseMora) == 0) {
					tv = 40;
				}
			} else if(cur == _HH_) {
				tv = (int16_t)(Tables_GetForwardRank(next) == kFrontR ? 48 : 62);
				if((ctrl & kStressField) == 0) {
					tv -= 1;
				}
				// quieter HH noise after a voiced phone
				if((pf & kVoicedF) != 0 && (ctrl & kJapaneseMora) == 0) {
					tv -= 2;
				}
			} else {
				tv = 0;
			}
		} else if(bt == kResonAmpType) {
			tv = Tables_GetNoiseIndex(cur);
			if(tv == kNoValue) {
				tv = 0;
			} else {
				int32_t rank = (next == _SIL_) ? Tables_GetBackwardRank(prev) : Tables_GetForwardRank(next);
				// only four rows exist: round vowels share the back row, row 3 holds the variant before a consonant
				if(rank == kRoundR) {
					rank = kBackR;
				} else if(rank == kConsonantR) {
					rank = kRoundR;
				}
				int32_t idx2 = tv + (_curBlockIndex - kAp2) + rank * 6;
				tv	     = _voiceNoiseAmplitudeTable[idx2];
				if(cur == _T_ && (next == _S_ || next == _Z_) && _curBlockIndex <= kAp6) {
					// T released into S shares its groove, so the burst is all high frequency
					tv = 0;
				}
				if(cur == _D_ && (nf & kConsonantF) != 0 && (nf & kLiqGlideF) == 0 && tv > 0) {
					// a coda D is barely released, a strong burst reads as a second stop
					tv = (int16_t)std::max(0, tv - 18);
				}
				if((cf & kVelar) != 0 && (((nf & kLiqGlideF) != 0 && next != _Y_) || ((nf & kVowelF) != 0 && Tables_GetForwardRank(next) == kBackR)) && _curBlockIndex >= kAp3) {
					// velar burst before a liquid or back vowel is compact near 1-1.5 kHz (lip rounding), before Y it stays fronted and high
					tv = 0;
				}
				if((PC(index + 1) & kPlosive_Release) != 0 && tv >= 4) {
					tv -= 4;
				}
			}
		}
		return tv;
	}

	// Returns the onset (first) target Hz value for the given phoneme index
	int32_t SpeechRenderer::GetFirstTarget(int32_t index) {
		int16_t t = GetTargetRaw(index);
		if(t < kNoValue) {
			int32_t i = t & 0x7FFF;
			t	  = _envelopeListTable[i];
			if(Tables_ControlBlockTypeTable[_curBlockIndex] == kFreqType) {
				t += (int16_t)AdjustColored(index, 0);
			}
		}
		return t;
	}

	// Returns the final target Hz value for the given phoneme index
	int32_t SpeechRenderer::GetLastTarget(int32_t index) {
		int16_t t = GetTargetRaw(index);
		if(t < kNoValue) {
			int32_t i = (t & 0x7FFF) + 2;
			t	  = _envelopeListTable[i];
			if(Tables_ControlBlockTypeTable[_curBlockIndex] == kFreqType) {
				t += (int16_t)AdjustColored(index, 1);
			}
		}
		return t;
	}

	int16_t SpeechRenderer::GetVoiceFormantValue(int32_t bi, int32_t phonemeId) const {
		bool male = (_voice.VoiceType == 0);
		switch(bi) {
			case kF1:
				return male ? Tables_GetMaleFormant1(phonemeId) : Tables_GetFemaleFormant1(phonemeId);
			case kF2:
				return male ? Tables_GetMaleFormant2(phonemeId) : Tables_GetFemaleFormant2(phonemeId);
			case kF3:
				return male ? Tables_GetMaleFormant3(phonemeId) : Tables_GetFemaleFormant3(phonemeId);
			case kBW1:
				return male ? Tables_GetMaleBandwidth1(phonemeId) : Tables_GetFemaleBandwidth1(phonemeId);
			case kBW2:
				return male ? Tables_GetMaleBandwidth2(phonemeId) : Tables_GetFemaleBandwidth2(phonemeId);
			case kBW3:
				return male ? Tables_GetMaleBandwidth3(phonemeId) : Tables_GetFemaleBandwidth3(phonemeId);
			default:
				return 0;
		}
	}

	// Sets up a 4-point interpolated formant trajectory for diphthong and glide phonemes.
	//
	// Diphthongs are characterized by continuous formant movement between two targets;
	// the trajectory is stored as a pair (p1,t1) -> (p2,t2) in the _diphEntries buffer.
	// [Lehiste & Peterson 1961]
	//
	// Coarticulatory adjustments are applied to both endpoints so that the glide into
	// and out of adjacent phonemes is smooth.
	void SpeechRenderer::GetDiphthongs(int32_t index) {
		ControlBlock& cb = _cb[_curBlockIndex];
		int32_t	      bt = Tables_ControlBlockTypeTable[_curBlockIndex];

		int16_t p1 = _envelopeListTable[index];
		int16_t t1 = _envelopeListTable[index + 1];
		int16_t p2 = _envelopeListTable[index + 2];
		int16_t t2 = _envelopeListTable[index + 3];

		t1 = (int16_t)ScalePrcnt(t1);
		t2 = (int16_t)ScalePrcnt(t2);

		if(bt == kFreqType) {
			int32_t artic = k1pct * 10;
			if(cb.prevP_END_Targ > 0) {
				p1 += (int16_t)(((cb.prevP_END_Targ - p1) * artic) >> 16);
			}
			p1 += (int16_t)AdjustColored(_curPhonBufIndex, 0);
			if(cb.nextP_START_Targ > 0) {
				p2 += (int16_t)(((cb.nextP_START_Targ - p2) * artic) >> 16);
			}
			p2 += (int16_t)AdjustColored(_curPhonBufIndex, 1);
		}

		int32_t rampTime = t2 - t1;
		int32_t diff	 = (p2 - p1) << kStepSizeRes;
		int32_t step	 = rampTime > 0
				       ? (rampTime < ReciprocalTableSize
					      ? (int32_t)(((int64_t)OvX(rampTime) * diff) >> 16)
					      : diff / rampTime)
				       : 0;

		cb.curP_START_Targ = p1;
		cb.curTarget_TIME  = t1;
		cb.curTarget_STEP  = 0;
		cb.curP_END_Targ   = p2;

		cb.ptrToTargetList		  = _nextDiphEntryIdx;
		_diphEntries[_nextDiphEntryIdx++] = t2;
		_diphEntries[_nextDiphEntryIdx++] = step;
		_diphEntries[_nextDiphEntryIdx++] = _curPhonDur;
		_diphEntries[_nextDiphEntryIdx++] = 0;
	}

	// Scales a duration percentage by the ratio of actual-to-canonical phoneme duration.
	// Produces a frame count proportional to how long this phoneme actually lasts.
	int32_t SpeechRenderer::ScalePrcnt(int32_t pct) {
		int64_t t = (pct * _curPhonPctOfMaxDur) >> 8;
		t	  = (_curPhonMaxDur * t / 100) >> 8;
		return t <= 0 ? 1 : (int32_t)t;
	}

	// High-rate intelligibility (Janse et al. 2003). See RateLin in SynthData.h.
	// Scales a fixed transition length toward the linear tempo. Full or zero-length
	// transitions pass through so held segments are not disturbed.
	int32_t SpeechRenderer::LinearizeTransTime(int32_t t) {
		if(t <= 0 || t >= _curPhonDur) return t;
		// At/below normal rate the scale is identity; leave the ramp untouched so the
		// baseline output stays bit-identical to the unscaled path.
		if(_transRateScaleQ16 >= 65536) return t;
		int64_t s = ((int64_t)t * _transRateScaleQ16) >> 16;
		// Cap each ramp at kMaxTransPct of the phoneme so a steady-state core always
		// survives. Without this the floored head+tail ramps consume short high-rate
		// phonemes whole, so formants never reach target (undershoot, "muddy" glides).
		int32_t cap = (_curPhonDur * kMaxTransPct) / 100;
		// Keep a minimum ramp so the delta is not stepped in a single frame (click),
		// unless the cap is tighter (very short phoneme wins to preserve the core).
		int32_t lo = t < kMinTransFrames ? t : kMinTransFrames;
		if(lo > cap) lo = cap;
		if(s < lo) s = lo;
		if(s > cap) s = cap;
		return (int32_t)s;
	}

	// Applies vowel-context coloring adjustments to diphthong endpoint formants.
	//
	// F3 is lowered before or after a liquid consonant (/r/-colored context).
	//
	// F2 adjustments model several coarticulatory effects:
	//   /l/ following a front vowel lowers F2 (dark-L effect). [Sproat & Fujimura 1993]
	//   /uw/ after an alveolar raises F2 (fronting by place assimilation).
	//   Stressed context halves the adjustment; unstressed context amplifies it.
	//
	// The entry parameter selects start (0) or end (1) of the trajectory.
	int32_t SpeechRenderer::AdjustColored(int32_t index, int32_t entry) {
		int32_t	 cur  = GP(index);
		int32_t	 next = GP(index + 1);
		int32_t	 prev = GP(index - 1);
		uint32_t cf   = PF(cur);
		uint32_t nf   = PF(next);
		uint32_t pf   = PF(prev);
		int32_t	 ctrl = PC(index);
		int32_t	 adj  = 0;

		if(_curBlockIndex == kF3) {
			if((cf & kVowel1F) != 0 && cur != _ER_ && ((pf & kLiqGlide2F) != 0 || (nf & kLiqGlide2F) != 0)) {
				adj = -150;
			}
		} else if(_curBlockIndex == kF2) {
			if(next == _LX_) {
				if((cf & kFrontF) != 0) {
					adj = -150;
				} else if((cur == _AY_ || cur == _OY_) && entry > 0) {
					adj = -250;
				}
			}
			if((prev == _LX_ || prev == _L_ || prev == _W_) && (cf & kFrontF) != 0) {
				adj = -150;
			}
			if(cur == _UW_ && (pf & kAlveolarF) != 0) {
				adj = 200;
			}
			if(entry > 0 && (cur == _UW_ || cur == _YU_) && (nf & kAlveolarF) != 0) {
				adj += 200;
			}
			if((ctrl & kStressField) != 0) {
				adj >>= 1;
			} else {
				adj += adj >> 1;
				if(entry > 0 && cur == _YU_) {
					adj = 400;
				}
			}
			if(adj > 400) {
				adj = 400;
			} else if(adj < -400) {
				adj = -400;
			}
		}
		return adj;
	}

	// Transitions: InitCtrlsForNewPhon, HeadRules, TailRules

	// Sets up envelope ramps for all 15 control blocks at the start of a new phoneme.
	//
	// For each block:
	//   1. Retrieve the phoneme's target (static Hz or diphthong trajectory).
	//   2. Apply coarticulatory undershoot to static frequency targets.
	//   3. Compute HEAD (onset) ramp parameters via HeadRules.
	//   4. Compute TAIL (offset) ramp parameters via TailRules.
	//   5. Apply onset-hardness scaling to the AV voicing block.
	//
	// Klattsch parameters (aspiration, tilt, effort, vibrato, tremolo) are linearly
	// interpolated across the phoneme duration from their previous values.
	void SpeechRenderer::InitCtrlsForNewPhon() {
		SetPhonContext(_curPhonBufIndex);
		FillPhonTargets();

		// Vowel Av staircase
		// per-vowel base relative to the mean plus a linear decline across the vowel, larger for schwa
		// stress needs no level rule, longer and higher stressed vowels already come out louder
		_avOffs = 0;
		_avDrop = 0;
		if((_curPhonFlags & kVowelF) != 0) {
			static const int8_t kVowelAvBase[23] = {1, 3, 0, -5, 0, 0, 0, 0, -4, -2, 3, 5, 1, -4, -2, -4, 2, 5, 0, 0, -4, -2, 3};
			bool		    schwa	     = (_curPhon == _AX_ || _curPhon == _IX_);
			_avOffs				     = schwa ? -3 : 0;
			_avDrop				     = schwa ? 3 : 2;
			if(_curPhon >= 0 && _curPhon < 23) _avOffs += kVowelAvBase[_curPhon];
		}

		int32_t dur = _curPhonDur;
		if(dur < 1) {
			dur = 1;
		}

		auto SetKStep = [&](int32_t idx, uint8_t targetVal) {
			int32_t target	   = targetVal << 16;
			_klattschStep[idx] = (target - _curKlattsch[idx]) / dur;
		};

		if(_curPhonBufIndex < _plan->PhonBufInIndex) {
			uint8_t aspTarg = _plan->AspirationBuf[_curPhonBufIndex];
			// the formants give it the following vowels colour
			if(aspTarg == 0 && (_prevPhonFlags & kStopF) != 0 && (_prevPhonFlags & kVoicedF) == 0 &&
			   (_curPhonFlags & kSonorant1F) != 0) {
				aspTarg = kPostStopAspiration;
			}
			SetKStep(kAspIdx, aspTarg);
			SetKStep(kTiltIdx, _plan->TiltBuf[_curPhonBufIndex]);
			SetKStep(kEffIdx, _plan->EffortBuf[_curPhonBufIndex] != 0 ? _plan->EffortBuf[_curPhonBufIndex] : 50); // unset is conversational
			SetKStep(kVibDIdx, _plan->VibDepthBuf[_curPhonBufIndex]);
			SetKStep(kVibRIdx, _plan->VibRateBuf[_curPhonBufIndex]);
			// Tremolo falls back to voice-level baseline when no explicit value is set
			uint8_t tremD = _plan->TremDepthBuf[_curPhonBufIndex] > 0 ? _plan->TremDepthBuf[_curPhonBufIndex] : _voiceTremDepth;
			uint8_t tremR = (_voiceTremDepth > 0 && _plan->TremRateBuf[_curPhonBufIndex] == 0) ? _voiceTremRate : _plan->TremRateBuf[_curPhonBufIndex];
			SetKStep(kTremDIdx, tremD);
			SetKStep(kTremRIdx, tremR);
		} else {
			for(int32_t i = 0; i < 7; i++) {
				_klattschStep[i] = (0 - _curKlattsch[i]) / dur;
			}
		}

		for(_curBlockIndex = 0; _curBlockIndex < kNumOfBlocks; _curBlockIndex++) {
			ControlBlock& cb = _cb[_curBlockIndex];
			int32_t	      bt = Tables_ControlBlockTypeTable[_curBlockIndex];

			cb.prevP_END_Targ   = cb.curP_END_Targ;
			cb.nextP_START_Targ = (int16_t)GetFirstTarget(_curPhonBufIndex + 1);
			cb.curTarget_OFFS   = 0;
			cb.ptrToTargetList  = -1;
			cb.onset_END_TIME = 0;
			cb.onset_VAL	  = 0;

			int16_t rawTarg = GetTargetRaw(_curPhonBufIndex);
			if(rawTarg < kNoValue) {
				// Diphthong: store the multi-point trajectory rather than a scalar target
				GetDiphthongs(rawTarg & 0x7FFF);
			} else {
				cb.curP_START_Targ = rawTarg;
				cb.curTarget_STEP  = 0;
				cb.curTarget_TIME  = _curPhonDur;

				if(bt == kFreqType) {
					// Duration-dependent formant undershoot (Lindblom 1963; the durational
					// dependence is confirmed for connected speech by Stalhammar, Karlsson &
					// Fant 1973). The tract approaches a formant target as a first-order system,
					// so the value reached at mid-vowel falls short of the canonical target by
					// an exponential factor of segment duration: short (hence unstressed) vowels
					// undershoot more because the articulators have less time to reach target.
					int32_t locusMid = (cb.prevP_END_Targ + cb.nextP_START_Targ) >> 1;

					if((_curPhonFlags & kVowelF) != 0) {
						// u = uMax * exp(-D/tau): Lindblom undershoot fraction in 16.16.
						constexpr float kUndershootMax	 = 0.35f; // ceiling on undershoot, lowered with the shorter vowels
						constexpr float kUndershootTauMs = 90.0f; // articulatory time constant
						constexpr float kStressedScale	 = 0.5f;  // stressed vowels hyperarticulate
						constexpr float kCentralFrac	 = 0.5f;  // weight of neutral-vowel pull
						float		durMs		 = (float)_curPhonDur * kFrameTime;
						float		u		 = kUndershootMax * expf(-durMs / kUndershootTauMs);
						if((_curPhonCtrl & kStressField) != 0) {
							u *= kStressedScale;
						}
						// unstressed er stays r colored in American English, keep the
						// F2/F3 of rhotic vowels out of the undershoot pull
						if((_curBlockIndex == kF2 || _curBlockIndex == kF3) &&
						   (_curPhon == _ER_ || (_curPhon >= _IR_ && _curPhon <= _UR_))) {
							u = 0.0f;
						}
						int32_t uq = (int32_t)(u * 65536.0f);
						// Coarticulatory undershoot toward the adjacent-segment locus.
						cb.curP_START_Targ += (int16_t)((locusMid - cb.curP_START_Targ) * uq >> 16);
						// Centralization toward the neutral vowel (F1=500 Hz, F2=1350 Hz,
						// Stalhammar et al. 1973), in the target reference domain; per-voice
						// tract scaling is applied downstream in SaveFrame.
						int32_t neutral = (_curBlockIndex == kF1) ? 500 : (_curBlockIndex == kF2) ? 1350
															  : -1;
						if(neutral >= 0) {
							int32_t uc = (int32_t)(u * kCentralFrac * 65536.0f);
							cb.curP_START_Targ += (int16_t)((neutral - cb.curP_START_Targ) * uc >> 16);
						}
					} else {
						// Non-vowel frequency blocks keep the original fixed coarticulatory blend.
						cb.curP_START_Targ += (int16_t)((locusMid - cb.curP_START_Targ) * (k1pct * 10) >> 16);
					}
				}
				cb.curP_END_Targ = cb.curP_START_Targ;
			}

			if(bt == kFreqType) {
				// Pull nextP_START_Targ 10% back toward the current end target so the
				// tail ramp meets the following phoneme at a blend rather than a hard step
				cb.nextP_START_Targ += (int16_t)((cb.curP_END_Targ - cb.nextP_START_Targ) * (k1pct * 10) >> 16);
			}

			// HEAD envelope: onset ramp from transLevel to curP_START_Targ over transTime
			_transLevel = (cb.prevP_END_Targ + cb.curP_START_Targ) >> 1;
			_transTime  = 32 / kFrameTime;
			HeadRules(cb, bt);
			_transTime = LinearizeTransTime(_transTime);

			// Onset hardness scales the AV ramp: 0 = soft (slow ramp from deep below),
			// 50 = neutral, 100 = hard (near-instant onset at target level)
			if(_curBlockIndex == kAV && _voiceOnsetHardness != 50) {
				float scale = (100 - _voiceOnsetHardness) / 50.0f;
				_transLevel = cb.curP_START_Targ + (int32_t)((_transLevel - cb.curP_START_Targ) * scale);
				_transTime  = (int32_t)(_transTime * scale);
				if(_transTime < 0) {
					_transTime = 0;
				}
				if(_transTime > _curPhonDur) {
					_transTime = _curPhonDur;
				}
			}

			// Capture the onset ramp. The offset ramp is computed next so the combined
			// transition cap can be applied before either envelope is built.
			int32_t headLevel = _transLevel;
			int32_t headTime  = _transTime;

			// TAIL envelope: offset ramp from curP_END_Targ toward the following target
			_transLevel = (cb.curP_END_Targ + cb.nextP_START_Targ) >> 1;
			_transTime  = 25 / kFrameTime;
			TailRules(cb, bt);
			_transTime	  = LinearizeTransTime(_transTime);
			int32_t tailLevel = _transLevel;
			int32_t tailTime  = _transTime;

			// Short-vowel coarticulatory undershoot: as a vowel shortens, scale the
			// onset/offset excursion toward the vowel's own target so it keeps a steady
			// nucleus instead of blurring (AH -> EH) or snapping through a halfway shape.
			// Vowel frequency blocks only; consonant place transitions are untouched.
			if(bt == kFreqType && (_curPhonFlags & kVowelF) != 0) {
				// cap each formant ramp at kMaxTransPct of the vowel at every rate
				int32_t cap = (_curPhonDur * kMaxTransPct) / 100;
				if(cap < 1) cap = 1;
				if(headTime > cap) headTime = cap;
				if(tailTime > cap) tailTime = cap;

				// Full excursion at/above kRefDurFrames; below it scale down, floored.
				constexpr int32_t kRefDurFrames = 12; // ~60ms at 5ms/frame
				constexpr int32_t kMinScaleQ16	= (65536 * 30) / 100;
				int32_t		  scaleQ16	= 65536;
				if(_curPhonDur < kRefDurFrames) {
					scaleQ16 = (_curPhonDur << 16) / kRefDurFrames;
					if(scaleQ16 < kMinScaleQ16) {
						scaleQ16 = kMinScaleQ16;
					}
				}
				headLevel = cb.curP_START_Targ +
					    (int32_t)(((int64_t)(headLevel - cb.curP_START_Targ) * scaleQ16) >> 16);
				tailLevel = cb.curP_END_Targ +
					    (int32_t)(((int64_t)(tailLevel - cb.curP_END_Targ) * scaleQ16) >> 16);
			}

			if(bt == kFreqType && (_curPhonFlags & kSonorant1F) != 0 && (_prevPhonFlags & kSonorant1F) != 0 &&
			   ((_curPhonFlags | _prevPhonFlags) & kLiqGlideF) != 0 && _prevPhon != _SIL_) {
				headLevel = cb.prevTailLevel;
			}
			cb.prevTailLevel = tailLevel;

			// the transition sits at the start of each segment, from the last emitted value
			// vowels then drift 30% toward the next segment and no segment has a tail.
			if(bt == kFreqType) {
				int32_t last = (_prevPhon == _SIL_) ? cb.prevP_END_Targ : _controlData[_curBlockIndex];
				if((_curPhonFlags & kVowelF) != 0) {
					headLevel = last;
					headTime  = kFormantHeadMs / kFrameTime;
					if((_prevPhonFlags & (kStopF | kLabialF | kVoicedF)) == (kStopF | kLabialF | kVoicedF)) {
						// labial release: lips open fast, keep the transition short so it does not read as /l/
						headTime = headTime / 2;
					}
					if((_prevPhonFlags & kFric) != 0 && (_prevPhonFlags & (kLabialF | kDentalF)) != 0) {
						// labiodental/dental fricatives barely constrain the tongue, the vowel starts near target
						headLevel = (last + cb.curP_START_Targ) / 2;
					}
					if(_prevPhon == _P_ && _curBlockIndex == kF2) {
						// P release: F2 moves during aspiration, a rise after voicing reads as /l/
						headLevel = (last + cb.curP_START_Targ) / 2;
					}
					if((_curPhonCtrl & kWord_Start) != 0 && _curBlockIndex == kF1) {
						// word-initial vowel opens near its F1, a low F1 onset reads as a DH before it
						headLevel = (last + cb.curP_START_Targ) / 2;
					}
					if((_prevPhonFlags & kNasalF) != 0 && _curBlockIndex == kF1) {
						// nasal release is abrupt, F1 jumps to the vowel as the velum closes
						headLevel = cb.curP_START_Targ;
					}
					if((_prevPhonFlags & kNasalF) != 0 && _curBlockIndex == kF2) {
						// F2 moves during the murmur, the vowel starts partway to its target
						headLevel = (last + cb.curP_START_Targ) / 2;
					}
					if(_prevPhon == _N_ && _curBlockIndex == kF2 && cb.curP_START_Targ > 1900) {
						// IY after N opens at its full F2, a rising start reads as an L or NG release
						headLevel = cb.curP_START_Targ;
					}
					if((_prevPhon == _DX_ || Tables_Analog(_prevPhon) == _PT_DX_) && _curBlockIndex == kF1) {
						// F1 jumps back as the tap releases
						headLevel = (last + 2 * cb.curP_START_Targ) / 3;
						headTime  = 15 / kFrameTime;
					}
					if(_prevPhon == _ES_R_ && (_curBlockIndex == kF1 || _curBlockIndex == kAV)) {
						// Spanish tap releases over 20 ms, a snap back leaves it inaudible
						headLevel = last;
						headTime  = 20 / kFrameTime;
					}
					if(_prevPhon == _SIL_ && _curPhon == _AX_ && _curBlockIndex == kF1) {
						// a glottal onset opens with a high F1, a low one reads as DH
						headLevel = cb.curP_START_Targ * 112 / 100;
						headTime  = 25 / kFrameTime;
					}
					if(_prevPhon == _W_ && _curBlockIndex == kF2) {
						// gradual glide release, an abrupt F2 rise is the cue for /l/
						headTime = 80 / kFrameTime;
					}
					if(_prevPhon == _R_ && _curBlockIndex == kF3) {
						// slower F3 rise out of R
						headTime = 100 / kFrameTime;
					}
					bool flatVowel = _curPhon >= Tables_kJapaneseBase && _curPhon < Tables_kJapaneseBase + Tables_kJapaneseCoreSize;
					// Portuguese and Spanish vowels are flat too, the nasal glides PT_YN and PT_WN keep their movement
					flatVowel = flatVowel || (_curPhon >= _PT_AA_ && _curPhon <= _PT_UWN_) || (_curPhon >= _ES_AA_ && _curPhon <= _ES_UW_);
					// Portuguese vowels still glide fully into and out of j and w, flattening hides glide
					auto isGlide  = [](int16_t ph) { return ph == _Y_ || ph == _W_ || ph == _PT_YN_ || ph == _PT_WN_ || ph == _ES_YOD_ || ph == _ES_W_; };
					bool flatHead = flatVowel && !(_curPhon >= _PT_AA_ && isGlide(_prevPhon));
					bool flatTail = flatVowel && !(_curPhon >= _PT_AA_ && isGlide(_nextPhon));
					if(flatHead) {
						// Japanese and Portuguese vowels start near their target, a long glide in from the consonant sounds like a diphthong
						headLevel = headLevel + (cb.curP_START_Targ - headLevel) * 3 / 4;
						if(headTime > 30 / kFrameTime) headTime = 30 / kFrameTime;
					}
					if(headTime > _curPhonDur / 2) headTime = _curPhonDur / 2;
					int32_t core = _vowCoreFrames;
					if(core > _curPhonDur - 1) core = _curPhonDur - 1;
					if(core < 0) core = 0;
					if(headTime > _curPhonDur - core) headTime = _curPhonDur - core;
					if(headTime < 0) headTime = 0;
					int32_t room = _curPhonDur - headTime - core;
					bool	vcLocus = _nextPhon != _SIL_ && (_nextPhonFlags & kVowelF) == 0 && Tables_GetForwardRank(_nextPhon) == kConsonantR;
					if(vcLocus) {
						// VC: run the locus transition inside the vowel so it lands before the closure
						// diphthongs too, else the place cue for "drapes" falls in the silent closure
						tailLevel = cb.curP_END_Targ + (tailLevel - cb.curP_END_Targ) * kVCLocusPct / 100;
						if((_nextPhonFlags & kLabialF) != 0) {
							// labial closure lowers every formant, aim at the consonant target itself
							tailLevel = cb.curP_END_Targ + (cb.nextP_START_Targ - cb.curP_END_Targ) * kVCLabialPct / 100;
						}
						tailTime  = std::min(std::max(tailTime, (int32_t)(kVCTransMs / kFrameTime)), room);
						if((_nextPhonFlags & (kLabialF | kNasalF)) == kLabialF && _curBlockIndex == kF2 && cb.curP_END_Targ > 1500) {
							// front vowels hold F2 until the lips close, an early fall reads as a dark L
							tailLevel = cb.curP_END_Targ + (tailLevel - cb.curP_END_Targ) * 60 / 100;
							tailTime  = std::min(tailTime, (int32_t)(20 / kFrameTime));
						}
						if((_nextPhonFlags & kStopF) != 0 || _nextPhon == _M_) {
							// formants hold until just before a stop or M closure, an early fall reads as a liquid
							int32_t vcMs = (_curBlockIndex == kF1) ? 10 : (_curBlockIndex == kF2) ? 30 : 25;
							tailTime     = std::min(tailTime, vcMs / kFrameTime);
						}
						if((_nextPhon == _N_ || _nextPhon == _NG_) && rawTarg >= kNoValue &&
						   _curPhon >= _IY_ && _curPhon <= _UR_) {
							// shorten the vowel tail and hold the target so the F1-nasal/F2-rise glide does not read as a schwa offglide
							int32_t vcMs = (_curBlockIndex == kF1) ? 10 : (_curBlockIndex == kF2) ? 30 : 25;
							tailTime     = std::min(tailTime, vcMs / kFrameTime);
							tailLevel    = cb.curP_END_Targ + (tailLevel - cb.curP_END_Targ) / 2;
						}
						if((_nextPhon == _DX_ || Tables_Analog(_nextPhon) == _PT_DX_) && _curBlockIndex == kF1) {
							// a tap barely disturbs the vowel, F1 holds until contact
							tailLevel = cb.curP_END_Targ;
						}
						if(_curBlockIndex == kF3 && cb.curP_END_Targ < 1800) {
							// r-coloring holds into the coda, the tongue leaves the retroflex shape late
							tailLevel = cb.curP_END_Targ + (tailLevel - cb.curP_END_Targ) / 2;
							tailTime  = std::min(tailTime, (int32_t)(25 / kFrameTime));
						}
					} else if(rawTarg >= kNoValue) {
						tailLevel = cb.curP_END_Targ + (cb.nextP_START_Targ - cb.curP_END_Targ) * kVowelDriftPct / 100;
						tailTime  = room;
					} else {
						tailTime = 0;
					}
					if(flatTail) {
						// and move only halfway toward the next sound
						tailLevel = cb.curP_END_Targ + (tailLevel - cb.curP_END_Targ) / 2;
					}
					if(_curPhon >= _PT_AA_ && _curPhon <= _PT_UWN_) {
						// one continuous path from last value through target toward next sound
						// F1 moves faster than F2/F3 at onset as jaw opens
						const bool f1 = _curBlockIndex == kF1;
						headLevel     = cb.curP_START_Targ + (last - cb.curP_START_Targ) * (f1 ? 35 : 60) / 100;
						headTime      = _curPhonDur * (f1 ? 20 : 50) / 100;
						tailTime      = _curPhonDur * (f1 ? 40 : 50) / 100;
						tailLevel     = cb.curP_END_Targ;
						if(_nextPhon != _SIL_) {
							tailLevel = cb.curP_END_Targ + (cb.nextP_START_Targ - cb.curP_END_Targ) * (f1 ? 60 : 70) / 100;
						}
						const bool nasal = _curPhon >= _PT_AXN_;
						if(nasal && (_nextPhon == _PT_YN_ || _nextPhon == _PT_WN_)) {
							// nasal vowel glides into its offglide over most of its length
							tailLevel = cb.nextP_START_Targ;
							tailTime  = _curPhonDur * 80 / 100;
							headTime  = std::min(headTime, _curPhonDur - tailTime);
						} else if(nasal && f1 && _nextPhon != _SIL_ && (_nextPhonFlags & kVowelF) == 0) {
							// before consonant F1 falls as nasal closes
							tailLevel = cb.curP_END_Targ * 60 / 100;
							tailTime  = _curPhonDur / 2;
						}
						if(f1 && (_nextPhon == _DX_ || Tables_Analog(_nextPhon) == _PT_DX_)) {
							// tap barely disturbs vowel, F1 holds until contact
							tailLevel = cb.curP_END_Targ;
						}
					}
				} else {
					if(headTime > 0) headLevel = last;
					if(_curPhon == _R_ && (_prevPhonFlags & kStopF) != 0 && _curBlockIndex == kF3 && headTime > 20 / kFrameTime) {
						// the tongue curls during the closure, a slow F3 fall after release reads as a schwa
						headTime = 20 / kFrameTime;
					}
					if((_curPhonFlags & (kLiqGlideF | kNasalF)) != 0 && _curPhon != _W_ && (_prevPhonFlags & kPlosFricF) != 0 && ((_prevPhonFlags & kStopF) == 0 || (_curPhonCtrl & kWord_Start) != 0) && headTime > 15 / kFrameTime) {
						// the tongue is in place when voicing starts, a glide out of the fricative reads as a schwa
						headTime = 15 / kFrameTime;
					}
					if((_curPhon == _DX_ || Tables_Analog(_curPhon) == _PT_DX_) && _curBlockIndex == kF1 && headTime > 10 / kFrameTime) {
						// F1 drops with the contact
						headTime = 10 / kFrameTime;
					}
					if((_curPhonFlags & kNasalF) != 0 && (_prevPhonFlags & kVowelF) != 0 && headTime > 20 / kFrameTime) {
						// oral closure is abrupt, a slow F2 glide through the murmur reads as NG
						headTime = 20 / kFrameTime;
					}
					tailTime = 0;
					if(_prevPhon >= _PT_AA_ && _prevPhon <= _PT_UWN_ && (_curPhonFlags & (kSonorConsonF | kNasalF)) != 0) {
						// after Portuguese vowel consonant settles quickly since vowel already moved toward it
						headTime = std::min((int32_t)(10 / kFrameTime), _curPhonDur / 2);
					}
					if(_nextPhon >= _PT_AA_ && _nextPhon <= _PT_UWN_ && (_curPhonFlags & kSonorConsonF) != 0 && (_curPhonFlags & kNasalF) == 0 && _curPhonDur > 2) {
						// oral sonorants start moving early toward following Portuguese vowel, nasals hold or they read as v
						tailLevel = cb.curP_END_Targ + (cb.nextP_START_Targ - cb.curP_END_Targ) / 2;
						tailTime  = std::min((int32_t)(25 / kFrameTime), _curPhonDur / 2);
					}
				}
			}

			cb.HEAD_offs = 0;
			cb.HEAD_step = 0;
			if(headTime > 0) {
				cb.HEAD_offs = (headLevel - cb.curP_START_Targ) << kStepSizeRes;
				if(cb.HEAD_offs != 0) {
					int32_t hs   = (int32_t)(((int64_t)OvX(headTime) * cb.HEAD_offs) / 65536);
					cb.HEAD_step = hs;
					cb.HEAD_offs = hs * headTime;
				}
			}

			// Keep the TAIL start in sync with the (possibly capped) transition length,
			// else the ramp accumulates for more frames than its step is sized for and
			// overshoots badly at high rate, swamping the diphthong's own trajectory.
			cb.TAIL_START_time = _curPhonDur - tailTime;
			if(cb.TAIL_START_time < 0) {
				cb.TAIL_START_time = 0;
			}
			cb.TAIL_offs = 0;
			cb.TAIL_step = 0;
			if(tailTime > 0) {
				int32_t ts = (tailLevel - cb.curP_END_Targ) << kStepSizeRes;
				if(ts != 0) {
					cb.TAIL_step = (int32_t)(((int64_t)OvX(tailTime) * ts) >> 16);
				}
			}
		}

		InsertBurst();
	}

	// Computes the onset transition (_transLevel, _transTime) for the current block.
	//
	// HeadRules determines how quickly and from what level the formant or amplitude
	// rises into the phoneme's steady-state target. Rules are organized by block type
	// and adjacent phoneme features.
	//
	// Frequency blocks (kFreqType):
	//   Sonorant onsets glide from the previous formant position. [Lehiste & Peterson 1961]
	//   Silence holds the previous tract shape for the full duration.
	//   Locus theory provides the C-V onset target. [Delattre et al. 1955]
	//   Transition times are scaled by phoneme duration ratio (shorter = faster).
	//
	// FNZ block: nasal zero shifts when entering or leaving a nasal context.
	//
	// Bandwidth blocks (kBWType): widen at voicing onset and at pause boundaries.
	//
	// Amplitude blocks: ramp up from below target to model adduction time.
	//   Plosive AV onset timing follows voice-onset-time data. [Lisker & Abramson 1964]
	//   Frication AF onset after voiced segments is gradual. [Klatt 1975]
	void SpeechRenderer::HeadRules(ControlBlock& cb, int32_t bt) {
		if(bt == kFreqType) {
			if((_curPhonFlags & kSonorant1F) != 0) {
				if((_curPhonFlags & kLiqGlideF) == 0) {
					// Lehiste & Peterson (1961) Table III: average initial transition durations
					// by consonant place of articulation (onset into vowel or nasal).
					// Labials ~5.1 cs, alveolars ~6.8-7.9 cs, velars ~7.8-8.8 cs.
					if((_prevPhonFlags & kLabialF) != 0) {
						_transTime = 55 / kFrameTime;
					} else if((_prevPhonFlags & kVelar) != 0) {
						_transTime = 80 / kFrameTime;
					} else if((_prevPhonFlags & (kAlveolarF | kDentalF)) != 0) {
						_transTime = 70 / kFrameTime;
					} else {
						_transTime = 45 / kFrameTime;
					}
					if((_prevPhonFlags & kLiqGlideF) != 0) {
						// Liquid-to-sonorant: start halfway between liquid endpoint and midpoint
						_transLevel = (cb.prevP_END_Targ + _transLevel) >> 1;
						if((_prevPhon == _L_ || _prevPhon == _EL_ || _prevPhon == _LX_) && _curBlockIndex == kF1) {
							// Dark-L raises F1 noticeably at the following vowel onset
							_transLevel += 80;
						} else if(_prevPhon == _R_ && _curBlockIndex != kF1) {
							_transTime = 70 / kFrameTime;
						}
					} else if(_curPhon == _HH_) {
						// HH is voiceless and inherits the previous tract shape
						_transLevel = (cb.prevP_END_Targ + _transLevel) >> 1;
					}
				} else {
					// Liquids and glides glide gently from the previous formant position
					_transLevel = (cb.prevP_END_Targ + _transLevel) >> 1;
					_transTime  = (_curPhon == _L_ || _curPhon == _EL_ || _curPhon == _LX_) ? 50 / kFrameTime : 32 / kFrameTime;
				}
			}

			if(_curPhon == _SIL_) {
				// Silence: no vocal tract so hold the previous formant for the full duration
				_transLevel = cb.prevP_END_Targ;
				_transTime  = _curPhonDur;
			} else {
				// Apply C-V locus (consonant on left transitions into this phoneme)
				// and V-C locus (this phoneme as vowel transitioning into a consonant on left)
				GetLocus(_curPhonBufIndex - 1, _curPhonBufIndex, C_V_type);
				GetLocus(_curPhonBufIndex, _curPhonBufIndex - 1, V_C_type);
				if((_prevPhonFlags & kStopF) != 0 && (_prevPhonFlags & kVoicedF) == 0 && _curBlockIndex == kF1) {
					// Aspirated release after a voiceless stop briefly raises F1
					// [Lisker & Abramson 1964]
					_transLevel += 100;
				}
				if((_curPhonFlags & kPlosFricF) != 0) {
					_transTime = (_curBlockIndex == kF1) ? 20 / kFrameTime : 30 / kFrameTime;
					if((_curPhonFlags & kStopF) != 0) {
						// Stop closure holds the tract frozen for the full duration
						_transTime = _curPhonDur;
						if((_prevPhonFlags & kSonorant1F) != 0) {
							// shorter closure transition after a sonorant
							_transTime = 30 / kFrameTime;
						}
					}
				}
				if((_curPhonFlags & kNasalF) != 0) {
					// F1 couples to the nasal cavity instantly (velum opens abruptly);
					// F2/F3 require the full phoneme duration to reach nasal resonance position
					_transTime = (_curBlockIndex == kF1) ? 0 : _curPhonDur;
					if((_curPhon == _N_ || _curPhon == _EN_) && Tables_GetBackwardRank(_prevPhon) == kFrontR) {
						// Front-vowel context shifts N/EN onset F2 and F3 downward
						if(_curBlockIndex == kF2) {
							_transLevel -= (_prevPhonFlags & kYGlideEndF) != 0 ? 200 : 100;
						} else if(_curBlockIndex == kF3) {
							_transLevel -= 100;
						}
					} else if(_curPhon == _M_ && _curBlockIndex == kF2 && (_prevPhonFlags & kYGlideEndF) != 0) {
						_transLevel -= 150;
					}
				}
			}

			if((_curPhonFlags & kPlosFricF) == 0 && Tables_GetBackwardRank(_prevPhon) != kConsonantR && _transTime > 0) {
				// Scale transition time by duration ratio: shorter vowels have faster
				// formant transitions because there is less time to reach the target.
				_transTime = 1 + (int32_t)((_curPhonPctOfMaxDur1 * _transTime) >> 16);
			}
		} else if(bt == kFNZType) {
			if((_prevPhonFlags & kNasalF) != 0 && (_curPhonFlags & kNasalF) == 0) {
				// Coming from a nasal: FNZ starts halfway between nasal base and target
				_transLevel = _nasalBaseFreq + ((_nasalTargFreq - _nasalBaseFreq) >> 1);
				_transTime  = 80 / kFrameTime;
			}
			if((_curPhonFlags & kNasalF) != 0) {
				_transLevel = _nasalTargFreq;
			}
		} else if(bt == kBWType) {
			// Bandwidths widen at voicing onset because the folds are not yet fully
			// adducted; BW1 widens more than BW2 since F1 is most sensitive to
			// glottal adduction state
			if((_curPhonFlags & kVoicedF) != 0) {
				if((_prevPhonFlags & kVoicedF) == 0 && _curBlockIndex == kBW1) {
					_transTime  = 50 / kFrameTime;
					_transLevel = (_cb[kF1].curP_START_Targ >> 3) + cb.curP_START_Targ;
				} else {
					_transTime = 40 / kFrameTime;
				}
			} else {
				_transTime = 20 / kFrameTime;
			}

			if(_prevPhon == _SIL_) {
				_transLevel = (kBW3 - bt) * 50 + cb.curP_START_Targ;
				_transTime  = 50 / kFrameTime;
			} else if(_curPhon == _SIL_) {
				_transLevel = (kBW3 - bt) * 50 + cb.prevP_END_Targ;
				if((_prev2PhonFlags & kVoicedF) == 0 && (_prevPhonCtrl & kPlosive_Release) != 0 && _curBlockIndex == kBW1) {
					_transLevel = 250;
				}
				_transTime = 50 / kFrameTime;
			}
			if((_prevPhonFlags & kNasalF) != 0) {
				// After a nasal, BW1 needs extra widening time because the velum is still
				// partially open at the start of the following oral phoneme
				_transLevel = cb.curP_START_Targ;
				if(_curBlockIndex == kBW2 && (_prevPhon == _N_ || _prevPhon == _EN_) && Tables_GetForwardRank(_curPhon) != kFrontR) {
					_transLevel += 60;
					_transTime = 60 / kFrameTime;
				} else if(_curBlockIndex == kBW1) {
					_transLevel += 70;
					_transTime = 100 / kFrameTime;
				}
			}
			if((_curPhonFlags & kNasalF) != 0) {
				// Nasal bandwidth is set directly by the target; no onset ramp needed
				_transTime = 0;
			}
		} else {
			// Amplitude blocks: ramp from slightly below target to model finite adduction time
			int32_t ampT = cb.curP_START_Targ - 10;
			if(_transLevel < ampT || (_prevPhonFlags & kStopF) != 0 || _prevPhon == _JH_) {
				_transLevel = ampT;
				if((_curPhonFlags & kPlosFricF) == 0) {
					_transTime = 20 / kFrameTime;
				}
				if(_curBlockIndex == kAV) {
					if(_prevPhon == _SIL_ && (_curPhonFlags & kVoicedF) != 0) {
						// Voiced onset from silence: slow ramp models gradual fold adduction
						_transLevel -= 8;
						_transTime = 45 / kFrameTime;
					}
					if((_prevPhonFlags & kPlosFricF) != 0) {
						_transLevel = ampT + 6;
					}
					if((_prevPhonFlags & kStopF) != 0) {
						_transLevel = cb.curP_START_Targ - 5;
					}
				}
			}
			if((_curPhonFlags & kVoicedF) != 0 && (_prevPhonFlags & kNasalF) != 0) {
				// Vowel after a nasal: voicing was already running, no AV ramp needed
				_transTime = 0;
			}
			if((_prevPhonFlags & kVoicedF) != 0 && (_curPhonFlags & kNasalF) != 0 && _curBlockIndex == kAV) {
				// Entering a nasal from a voiced segment: velum coupling is immediate
				_transTime = 0;
			}
			if(_curBlockIndex == kAV && _curPhon >= _ES_AA_ && _curPhon <= _ES_UW_ && (_prevPhonFlags & kVoicedF) == 0 && _prevPhon != _SIL_) {
				// Spanish vowel after a voiceless consonant ramps its voicing in, a full-level onset jumps
				_transLevel = cb.curP_START_Targ - 24;
				_transTime  = 30 / kFrameTime;
			}
			if(_curBlockIndex == kAV && (_curPhonFlags & kVowelF) != 0 && (_curPhonCtrl & kWord_Start) != 0) {
				// word-initial vowel: glottal attack at full level, a rising onset reads as DH
				_transTime = 0;
			}
			ampT = cb.prevP_END_Targ - 10;
			if(_transLevel < ampT) {
				_transLevel = ampT - 3;
				if(_curPhon == _SIL_) {
					_transTime = 70 / kFrameTime;
				}
			}
			// no head ramp, release steps straight from closure to full
			if(_curBlockIndex >= kAp2 && (_curPhonFlags & kAffricateF) != 0) {
				_transTime  = 0;
				_transLevel = cb.curP_START_Targ;
			}
			if(_curBlockIndex == kAV && (_curPhonFlags & kPlosiveF) != 0) {
				// Plosive AV onset is brief to reach the closure voicing state quickly
				// [Lisker & Abramson 1964]
				_transTime = 10 / kFrameTime;
				if((_curPhonFlags & kStopF) != 0 && (_prevPhonFlags & kSonorant1F) != 0) {
					// voicing carries into the closure after a sonorant
					_transLevel = cb.prevP_END_Targ;
					_transTime  = ((_curPhonFlags & kVoicedF) != 0 ? 30 : 25) / kFrameTime;
					if((_curPhonCtrl & kWord_Start) != 0) {
						// voicing dies quickly at a word juncture, so the closure gap marks the boundary
						_transTime = ((_curPhonFlags & kVoicedF) != 0 ? 20 : 10) / kFrameTime;
					}
				}
			}
			if(_curBlockIndex == kAF) {
				if(_curPhon == _SIL_ || _curPhon == _F_ || _curPhon == _TH_ || _curPhon == _S_ || _curPhon == _SH_) {
					if((_prevPhonFlags & kVoicedF) != 0 && (_prevPhonFlags & kPlosFricF) == 0) {
						// Frication onset after a voiced sonorant ramps gradually so that
						// devoicing is not abrupt. [Klatt 1975]
						// a short exhale into a pause too short to inhale in
						if(_curPhon == _SIL_) {
							_transTime  = (IsBreathPause(_curPhonDur) ? 80 : 40) / kFrameTime;
							_transLevel = 52;
						} else {
							_transTime  = 45 / kFrameTime;
							_transLevel = 48;
						}
					}
				}
			}
			bool vlFric = (_curPhonFlags & (kPlosFricF | kStopF | kVoicedF)) == kPlosFricF;
			if(_curBlockIndex == kAV && vlFric && (_prevPhonFlags & kVoicedF) != 0) {
				// folds abduct at frication onset, so voicing dies within the first frames
				_transTime = 10 / kFrameTime;
			}
			bool prevVlFric = (_prevPhonFlags & (kPlosFricF | kStopF | kVoicedF)) == kPlosFricF;
			if(_curBlockIndex >= kAF && prevVlFric && (_curPhonFlags & kSonorant1F) != 0) {
				// frication ends before voicing takes over
				_transTime = 10 / kFrameTime;
			}
		}

		if(_transTime > _curPhonDur) {
			_transTime = _curPhonDur;
		}
		if(_transTime > 130 / kFrameTime) {
			_transTime = 130 / kFrameTime;
		}
		if(_transTime < 0) {
			_transTime = 0;
		}
	}

	// Computes the offset transition (_transLevel, _transTime) for the current block.
	//
	// TailRules mirrors HeadRules but looks ahead at _nextPhon rather than back at
	// _prevPhon. The TAIL envelope governs how the formant or amplitude leaves its
	// steady-state value toward the onset of the following phoneme.
	//
	// Frequency blocks: locus theory provides the V-C departure target.
	//   [Delattre et al. 1955], [Liberman et al. 1954]
	//   Transition times are scaled by a slightly tighter duration ratio so that
	//   offset transitions are a little shorter than onset ones.
	//
	// Amplitude blocks: plosive and affricate AV tail timing follows VOT conventions.
	//   [Lisker & Abramson 1964], [Klatt 1975]
	void SpeechRenderer::TailRules(ControlBlock& cb, int32_t bt) {
		if(bt == kFreqType) {
			if((_curPhonFlags & kSonorant1F) != 0) {
				// Lehiste & Peterson (1961) Table III: offset transition durations by
				// following consonant place of articulation.
				if((_nextPhonFlags & kLabialF) != 0) {
					_transTime = 55 / kFrameTime;
				} else if((_nextPhonFlags & kVelar) != 0) {
					_transTime = 80 / kFrameTime;
				} else if((_nextPhonFlags & (kAlveolarF | kDentalF)) != 0) {
					_transTime = 70 / kFrameTime;
				} else {
					_transTime = 45 / kFrameTime;
				}
				if((_curPhonFlags & kLiqGlideF) == 0) {
					if((_nextPhonFlags & kLiqGlideF) != 0) {
						if(_curBlockIndex == kF3) {
							_transTime = 60 / kFrameTime;
						}
						_transLevel = (cb.curP_END_Targ + _transLevel) >> 1;
					} else if(_nextPhon == _HH_) {
						_transLevel = (cb.curP_END_Targ + _transLevel) >> 1;
					}
				} else {
					if((_nextPhonFlags & kLiqGlideF) == 0) {
						_transLevel = (cb.curP_END_Targ + _transLevel) >> 1;
						_transTime  = (_curPhon == _L_ || _curPhon == _EL_ || _curPhon == _LX_) ? 40 / kFrameTime : 20 / kFrameTime;
					} else {
						_transLevel = (cb.curP_END_Targ + _transLevel) >> 1;
						_transTime  = 40 / kFrameTime;
					}
				}
			}

			if(_nextPhon == _SIL_) {
				_transTime = 0;
			} else {
				// Apply V-C locus (next consonant) and C-V locus (this phoneme as consonant)
				GetLocus(_curPhonBufIndex + 1, _curPhonBufIndex, V_C_type);
				GetLocus(_curPhonBufIndex, _curPhonBufIndex + 1, C_V_type);
				if((_curPhonFlags & kPlosFricF) != 0) {
					_transTime = (_curBlockIndex == kF1) ? 20 / kFrameTime : 30 / kFrameTime;
					if((_curPhonFlags & kStopF) != 0) {
						_transTime = _curPhonDur;
						if((_curPhonFlags & kVoicedF) == 0 && _curBlockIndex == kF1) {
							_transLevel += 100;
						}
					}
				}
				if((_curPhonFlags & kNasalF) != 0) {
					_transTime = (_curBlockIndex == kF1) ? 0 : _curPhonDur;
					if((_curPhon == _N_ || _curPhon == _EN_) && Tables_GetForwardRank(_nextPhon) == kFrontR) {
						if(_curBlockIndex == kF2) {
							_transLevel -= 100;
							if((_nextPhonFlags & kYGlideStartF) != 0) {
								_transLevel -= 100;
							}
						} else if(_curBlockIndex == kF3) {
							_transLevel -= 100;
						}
					} else if(_curPhon == _M_ && _curBlockIndex == kF2 && (_nextPhonFlags & kYGlideStartF) != 0) {
						_transLevel -= 150;
					}
				}
			}

			if((_curPhonFlags & kPlosFricF) == 0 && Tables_GetForwardRank(_nextPhon) != kConsonantR && _transTime > 0) {
				_transTime = 1 + (int32_t)((_curPhonPctOfMaxDur2 * _transTime) >> 16);
			}
		} else if(bt == kFNZType) {
			if((_nextPhonFlags & kNasalF) != 0 && (_curPhonFlags & kNasalF) == 0) {
				_transLevel = _nasalTargFreq;
				_transTime  = 80 / kFrameTime;
			}
		} else if(bt == kBWType) {
			if((_curPhonFlags & kVoicedF) != 0) {
				_transTime = 40 / kFrameTime;
				if((_nextPhonFlags & kVoicedF) == 0 && _curBlockIndex == kBW1) {
					_transTime  = 50 / kFrameTime;
					_transLevel = (_cb[kF1].curP_START_Targ >> 3) + cb.curP_END_Targ;
				}
			} else {
				_transTime = 20 / kFrameTime;
			}
			if(_nextPhon == _SIL_) {
				// glottis only opens into a breath pause, widening otherwise reads as a nasal
				_transLevel = (IsBreathPause(_nextPhonDur) ? (kBW3 - bt) * 50 : 0) + cb.curP_END_Targ;
				_transTime  = 50 / kFrameTime;
			} else if(_curPhon == _SIL_) {
				_transLevel = (kBW3 - bt) * 50 + cb.nextP_START_Targ;
				_transTime  = 50 / kFrameTime;
			}
			if((_nextPhonFlags & kNasalF) != 0) {
				_transLevel = cb.curP_END_Targ;
				if(_curBlockIndex == kBW2 && (_nextPhon == _N_ || _nextPhon == _EN_) && Tables_GetForwardRank(_curPhon) != kFrontR) {
					_transLevel += 60;
					_transTime = 60 / kFrameTime;
				} else if(_curBlockIndex == kBW1) {
					_transLevel += 100;
					_transTime = 100 / kFrameTime;
				}
			}
			if((_curPhonFlags & kNasalF) != 0) {
				_transTime = 0;
			}
		} else {
			int32_t ampT = cb.nextP_START_Targ - 10;
			if(_transLevel < ampT) {
				_transLevel = ampT;
				if(_curPhon == _SIL_) {
					_transTime = 70 / kFrameTime;
				}
			}

			bool gotoEnd = false;
			if(_curBlockIndex == kAV && _transLevel < cb.nextP_START_Targ) {
				if(_curPhon != _V_ && _curPhon != _DH_ && _curPhon != _JH_ && _curPhon != _ZH_ && _curPhon != _Z_) {
					_transTime = 0;
					if((_curPhonFlags & (kStopF | kAffricateF)) != 0) {
						if((_curPhonFlags & kVoicedF) != 0) {
							_transLevel = cb.curP_END_Targ - 3;
							_transTime  = 45 / kFrameTime;
						} else {
							_transTime = 0;
						}
						gotoEnd = true;
					}
				}
			}

			if(!gotoEnd) {
				if((_curPhonFlags & kVoicedF) != 0 && (_nextPhonFlags & kNasalF) != 0) {
					_transTime = 0;
				}
				if((_curPhonFlags & kNasalF) != 0) {
					bool nextVoicedNonStop = (_nextPhonFlags & kVoicedF) != 0 && (_curPhonFlags & kPlosFricF) == 0 && (_nextPhonCtrl & kPlosive_Release) == 0;
					_transTime	       = nextVoicedNonStop ? 0 : 40 / kFrameTime;
				}
				ampT = cb.curP_END_Targ - 10;
				if((_curPhonFlags & kPlosiveF) != 0) {
					_transTime = 15 / kFrameTime;
					if((_curPhonFlags & kStopF) != 0 || _curPhon == _DX_ || Tables_Analog(_curPhon) == _PT_DX_ || _curPhon == _QX_ || _curPhon == _DD_) {
						ampT = cb.curP_END_Targ;
					}
				}
				if(_transLevel < ampT) {
					_transLevel = ampT - 3;
					_transTime  = 20 / kFrameTime;
				}
				if(_curBlockIndex == kAV) {
					if(_transLevel < ampT || (ampT > 0 && (_nextPhonCtrl & kPlosive_Release) != 0)) {
						_transLevel = ampT + 3;
						if(_nextPhon == _SIL_ || (_nextPhonCtrl & kPlosive_Release) != 0) {
							_transTime = 75 / kFrameTime;
						}
						if(_nextPhon == _SIL_ && (_curPhon == _LX_ || _curPhon == _EL_)) {
							_transTime = _curPhonDur;
						}
					}
				}
				if(_nextPhon >= _P_) {
					if((_curPhonFlags & kNasalF) == 0 || _curBlockIndex != kAV) {
						_transTime = 0;
					}
				}
				if(_curBlockIndex == kAF) {
					if(_curPhon == _F_ || _curPhon == _TH_ || _curPhon == _S_ || _curPhon == _SH_) {
						if((_nextPhonFlags & kVoicedF) != 0 && (_nextPhonFlags & kPlosFricF) == 0) {
							// Frication offset into a voiced sonorant ramps down gradually
							// [Klatt 1975]
							_transTime  = 40 / kFrameTime;
							_transLevel = 52;
						}
					}
					if((_curPhonFlags & kVowelF) != 0 && _nextPhon == _SIL_ && IsBreathPause(_nextPhonDur)) {
						_transTime  = 130 / kFrameTime;
						_transLevel = 52;
					}
				}
			}
		}

		if(_transTime > _curPhonDur) {
			_transTime = _curPhonDur;
		}
		if(_transTime > 130 / kFrameTime) {
			_transTime = 130 / kFrameTime;
		}
		_cb[_curBlockIndex].TAIL_START_time = _curPhonDur - _transTime;
		if(_transTime < 0) {
			_transTime = 0;
		}
	}

} // namespace KonTalk
