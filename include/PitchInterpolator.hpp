#ifndef SHARPVOX_PITCH_INTERPOLATOR_H
#define SHARPVOX_PITCH_INTERPOLATOR_H

#include <cstdint>
#include <vector>
#include "PhonemeDefs.hpp"
#include "SynthData.hpp"
#include "VoiceData.hpp"
#include "FujisakiPitchModel.hpp"

// windows builds lack M_PI
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace KonTalk {

	// Generates F0 via the Fujisaki-Bartman model (phrase + accent commands,
	// ported from TGSpeechBox) or portamento for singing.  Pitch-buffer events
	// fire the phrase/accent filters; the clause is centered on its voiced-frame
	// mean so Intonation/PitchRange scale the movement, not the level.
	class PitchInterpolator {
	    public:
		explicit PitchInterpolator(const ClausePlan& plan);

		int16_t Step();

		void DoNote(int32_t phonIndex);

		// Debug accessors - valid immediately after Step().
		int32_t DbgF0() const {
			return _controlF0;
		}
		int32_t DbgFujiExcursion() const {
			return _dbgFujiExcursion;
		}
		int32_t DbgPhraseResp() const {
			return _dbgPhraseResp;
		}
		int32_t DbgAccentResp() const {
			return _dbgAccentResp;
		}
		int32_t DbgBaselineOffset() const {
			return _dbgBaselineOffset;
		}
		int32_t DbgTotalOffset() const {
			return _dbgTotalOffset;
		}
		int32_t DbgPitchBufTime() const {
			return _curPitchBufTime;
		}
		int32_t DbgNextPitchBufTime() const {
			return _nextPitchBufTime;
		}
		int32_t DbgPitchBufOutIndex() const {
			return _pitchBufOutIndex;
		}

	    private:
		const ClausePlan& _plan;

		// Pitch buffer tracking
		int16_t _nextPitchBufTime;
		int32_t _pitchBufOutIndex;
		int32_t _curPitchBufTime;

		// Phoneme advance (Targ path - lookahead for phoneme pitch offsets)
		int32_t _phonIndexTarg;
		int32_t _timeIntoPhonTarg;
		int32_t _curPhonDurCc;
		int32_t _phonDurDelay;

		// Phoneme pitch offsets
		int32_t _uvPhonPitchTarg;
		int32_t _phonPitchOffset1;

		// Declination ramp (linear in log-pitch = exponential F0 decay)
		int32_t		     _baselineStartOffset;
		int32_t		     _baselineEndOffset;
		int64_t		     _downRampOffset;
		int64_t		     _downRampStep;
		std::vector<int64_t> _rampSteps;
		int32_t		     _curRamp;

		// Voice parameters
		int64_t _vpIntonation;
		int64_t _vpPitchRange;
		int32_t _vpBaselinePitch;

		// Fujisaki model knobs (from plan.Pitch)
		int64_t _vpFujiPhraseAmp;	   // Q16 nepers
		int64_t _vpFujiPrimaryAccentAmp;   // Q16 nepers
		int64_t _vpFujiSecondaryAccentAmp; // Q16 nepers
		int64_t _vpFujiEmphaticAccentAmp;  // Q16 nepers
		double	_vpFujiMonoAccentDurScale; // mono-syllable accent duration scale
		double	_headScale;		   // accent sizes relative to default voice
		double	_nuclearScale;
		double	_finalFallScale;
		int32_t _moraFallPitch; // pitch units

		// Vibrato
		int64_t _vibratoDepth1;
		int64_t _vibratoDepth2;
		int64_t _vibratoFreq;
		int32_t _vibratoPhase1;

		// Flutter: two fixed-freq oscillators (~5 Hz, ~3 Hz), difference applied post-range-scale
		int32_t _flutterPhaseA;
		int32_t _flutterPhaseB;

		// Singing state
		bool	_singing;
		bool	_hzGlide;
		bool	_musicalNoteActive;
		int64_t _portamentoAccum;
		int64_t _portamentoStep;
		bool	_newPortaTarget;
		bool	_newSentence;
		int32_t _speechRate;

		// Fujisaki-Bartman filter state (phrase + accent command filters)
		FujisakiPitchModel _fuji;
		// Smoothed boundary-tone offset (one-pole IIR over _punctOffset steps)
		int32_t _punctSmooth;
		int32_t _f0Smooth;
		bool	_f0SmoothPrime;

		// Clause-final shaping data: last vowel window for the statement drop,
		// per-word vowel counts / primary tracking, frame->phoneme lookup.
		std::vector<int32_t> _wordNuclei;     // vowel-nucleus count per phoneme's word
		std::vector<int32_t> _phonStartFrame; // cumulative start frame per phoneme (frame->phoneme lookup)
		int32_t		     _lastVowelStartFrame;
		int32_t		     _lastVowelDur;
		int32_t		     _clauseFrame;
		bool		     _japanese = false;
		int32_t		     _phraseFireFrame; // clause frame of the last phrase command fire

		// Continuation-clause level offset (pitch units, pre-scaling)
		int32_t _clauseLevel;

		// Voiced-frame mean offset, precomputed in BuildFujiProsody; subtracted
		// before Intonation/PitchRange scaling so PitchHz is the clause average.
		int32_t _fujiMeanOffset;

		// Boundary tone pitch offset (comma, question, tilde), smoothed by the IIR
		int32_t _punctOffset;

		int32_t _controlF0;
		int32_t _voiceNaturalPitch;
		int64_t _curPhonCtrlSinging;

		// Debug snapshot populated each Step() - zero during singing.
		int32_t _dbgFujiExcursion;
		int32_t _dbgPhraseResp;
		int32_t _dbgAccentResp;
		int32_t _dbgBaselineOffset;
		int32_t _dbgTotalOffset;

		// Constants
		static constexpr int32_t kFrameTime   = 5;
		static constexpr int32_t pct	      = 655;
		static constexpr int32_t k100percent  = 0x10000;
		// accent pulse length window, Japanese accents last as long as the high moras
		static constexpr int32_t kMinAccentPulseFrames	 = 9;
		static constexpr int32_t kMaxAccentPulseFrames	 = 52;

		// Japanese accents rise before first high mora and fall after last
		static constexpr int32_t kJapaneseAccentHang  = 24;
		static constexpr double	 kJapaneseAccentScale = 1.6;
		static constexpr double	 kJapanesePhraseScale = 0.3;

		// phrase filter rise time, 65 frames = 325 ms (alpha ~3.1/s), in the range fitted to English read speech, the TGSpeechBox default of 39 frames made the phrase hump peak and decay too early.
		static constexpr int32_t kPhraseLenFrames = 65;

		// yes/no question nuclear accent scale
		static constexpr double kQuestionNuclearScale = 0.4;
		// Spanish marks stress mostly by pitch, prenuclear peaks are larger and the nuclear accent is low
		static constexpr double kSpanishHeadScale    = 1.8;
		static constexpr double kSpanishNuclearScale = 0.3;

		// level drop per continuation clause (after a comma), pitch units ~1.1 semitones at the default range, capped at two clauses.
		static constexpr int32_t kContinuationClauseLevel = -24;

		// clause start deaccenting, scale early accents by (1 - scale*humpFrac) where humpFrac tracks the phrase hump, so the first word doesn't stack
		// phrase lift + accent into a near octave spike.
		static constexpr double	 kPhraseStartAccentScale = 0.70;
		static constexpr int32_t kPhraseHumpFrames	 = 2 * FujisakiPitchModel::kDefaultPhraseLenFrames; // 78 = ~390 ms

		// Pitch units per neper: 256/ln(2) ~= 369.3 (256 units/octave)
		static constexpr double kPitchUnitsPerNeper = 369.3246;

		static int32_t HzToPitch(int32_t hz);

		int16_t GetPhon(int32_t index) const;
		int64_t GetPhonCtrl(int32_t index) const;

		// Fires all pitch-buffer events due this frame.  Shared by the live
		// loop and the BuildFujiProsody replay so both fire events identically.
		void FirePitchEvents();

		// One frame of the intonation model (declination + phrase/accent +
		// boundary tone + clause shaping); returns the raw log-pitch offset.
		// userPitch is excluded from the mean centering so level shifts survive.
		int32_t ComputeIntonationOffset(int32_t userPitch);

		// Fires one accent command; flags select the accent type/amplitude.
		void FireAccentEvent(int16_t flags, int32_t durationFrames);

		// Precomputes per-word vowel data, the last-vowel window, and the
		// clause mean offset by replaying the intonation profile.
		void BuildFujiProsody();

		struct PitchPoint {
			int32_t frame;
			double	level;
		};
		std::vector<PitchPoint> _commands; // accent level commands, nepers
		std::vector<PitchPoint> _pulls;	   // consonant and vowel pull, semitones

		// rules to accent commands, standing is what phrase and ramp already give
		void   BuildCommands(const std::vector<double>& standing);
		double CommandAt(int32_t frame) const;
		double PullAt(int32_t frame) const;
		void   RestorePitchState();

		void FirePhraseCommand();

		void Interpolate_Pitch();
	};

} // namespace KonTalk

#endif // SHARPVOX_PITCH_INTERPOLATOR_H
