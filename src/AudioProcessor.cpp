#include "../include/AudioProcessor.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace KonTalk {

	// Slots that have no name are nullptr.
	const char* const AudioProcessor::PhonemeNamesTable[] = {
	    /* 0 */ "IY",
	    /* 1 */ "IH",
	    /* 2 */ "EH",
	    /* 3 */ "AE",
	    /* 4 */ "IX",
	    /* 5 */ "AX",
	    /* 6 */ "ER",
	    /* 7 */ "AH",
	    /* 8 */ "AA",
	    /* 9 */ "AO",
	    /* 10 */ "UH",
	    /* 11 */ "UW",
	    /* 12 */ "EY",
	    /* 13 */ "AY",
	    /* 14 */ "OY",
	    /* 15 */ "AW",
	    /* 16 */ "OW",
	    /* 17 */ "YU",
	    /* 18 */ "IR",
	    /* 19 */ "XR",
	    /* 20 */ "AR",
	    /* 21 */ "OR",
	    /* 22 */ "UR",
	    /* 23 SIL */ nullptr,
	    /* 24 */ "M",
	    /* 25 */ "N",
	    /* 26 */ "NG",
	    /* 27 */ "W",
	    /* 28 */ "Y",
	    /* 29 */ "R",
	    /* 30 */ "L",
	    /* 31 */ "RX",
	    /* 32 */ "LX",
	    /* 33 */ "EL",
	    /* 34 */ "EN",
	    /* 35 */ "F",
	    /* 36 */ "V",
	    /* 37 */ "TH",
	    /* 38 */ "DH",
	    /* 39 */ "S",
	    /* 40 */ "Z",
	    /* 41 */ "SH",
	    /* 42 */ "ZH",
	    /* 43 */ "HH",
	    /* 44 */ "P",
	    /* 45 */ "B",
	    /* 46 */ "T",
	    /* 47 */ "D",
	    /* 48 */ "K",
	    /* 49 */ "G",
	    /* 50 */ "CH",
	    /* 51 */ "JH",
	    /* 52 */ "TX",
	    /* 53 */ "DX",
	    /* 54 */ "QX",
	    /* 55 */ "DD",
	    /* 56 */ "AYX",
	    /* 57 */ "EYX",
	    /* 58 */ "OYX",
	    /* 59 */ "AWX",
	    /* 60 */ "OWX",
	    /* 61 */ "YUX",
	    /* 62 */ "JP_A",
	    /* 63 */ "JP_I",
	    /* 64 */ "JP_U",
	    /* 65 */ "JP_E",
	    /* 66 */ "JP_O",
	    /* 67 */ nullptr,
	    /* 68 */ nullptr,
	    /* 69 */ nullptr,
	    /* 70 */ nullptr,
	    /* 71 */ nullptr,
	    /* 72 */ nullptr,
	    /* 73 */ nullptr,
	    /* 74 */ nullptr,
	    /* 75 */ nullptr,
	    /* 76 */ nullptr,
	    /* 77 */ nullptr,
	    /* 78 */ nullptr,
	    /* 79 */ nullptr,
	    /* 80 */ nullptr,
	    /* 81 */ nullptr,
	    /* 82 */ nullptr,
	    /* 83 */ nullptr,
	    /* 84 */ nullptr,
	    /* 85 */ nullptr,
	    /* 86 */ nullptr,
	    /* 87 */ nullptr,
	    /* 88 */ nullptr,
	    /* 89 */ nullptr,
	    /* 90 */ nullptr,
	    /* 91 */ nullptr,
	    /* 92 */ nullptr,
	    /* 93 */ nullptr,
	    /* 94 */ "PT_AA",
	    /* 95 */ "PT_EY",
	    /* 96 */ "PT_EH",
	    /* 97 */ "PT_IY",
	    /* 98 */ "PT_OW",
	    /* 99 */ "PT_AO",
	    /* 100 */ "PT_UW",
	    /* 101 */ "PT_AX",
	    /* 102 */ "PT_IH",
	    /* 103 */ "PT_UH",
	    /* 104 */ "PT_AXN",
	    /* 105 */ "PT_EYN",
	    /* 106 */ "PT_IYN",
	    /* 107 */ "PT_OWN",
	    /* 108 */ "PT_UWN",
	    /* 109 */ "PT_YN",
	    /* 110 */ "PT_WN",
	    /* 111 */ "PT_DX",
	    /* 112 */ "PT_KH",
	    /* 113 */ "ES_AA",
	    /* 114 */ "ES_EY",
	    /* 115 */ "ES_IY",
	    /* 116 */ "ES_OW",
	    /* 117 */ "ES_UW",
	    /* 118 */ "ES_P",
	    /* 119 */ "ES_B",
	    /* 120 */ "ES_T",
	    /* 121 */ "ES_D",
	    /* 122 */ "ES_K",
	    /* 123 */ "ES_G",
	    /* 124 */ "ES_F",
	    /* 125 */ "ES_V",
	    /* 126 */ "ES_TH",
	    /* 127 */ "ES_DH",
	    /* 128 */ "ES_S",
	    /* 129 */ "ES_Z",
	    /* 130 */ "ES_SH",
	    /* 131 */ "ES_ZH",
	    /* 132 */ "ES_CH",
	    /* 133 */ "ES_JH",
	    /* 134 */ "ES_X",
	    /* 135 */ "ES_M",
	    /* 136 */ "ES_N",
	    /* 137 */ "ES_NY",
	    /* 138 */ "ES_NG",
	    /* 139 */ "ES_L",
	    /* 140 */ "ES_LY",
	    /* 141 */ "ES_R",
	    /* 142 */ "ES_RR",
	    /* 143 */ "ES_Y",
	    /* 144 */ "ES_W",
	    /* 145 */ "ES_BETA",
	    /* 146 */ "ES_GAMMA",
	    /* 147 */ "ES_YOD",
	};
	const int32_t AudioProcessor::PhonemeNamesCount = sizeof(PhonemeNamesTable) / sizeof(PhonemeNamesTable[0]);

	// Constructor

	AudioProcessor::AudioProcessor(const VoiceData& voice) {
		// CalcRampSteps only fills one entry per phrase reset; zero the rest so
		// PitchInterpolator never reads garbage when resets outnumber ramps.
		std::fill(_rampSteps, _rampSteps + kMaxRamps, (int64_t)0);
		InitFromVoice(voice);
	}

	void AudioProcessor::InitFromVoice(const VoiceData& vd) {
		_speechRate	   = vd.Rate;
		_vpRiseAmt	   = vd.RiseAmt;
		_vpAssertiveness   = vd.Assertiveness;
		_vpBaselineFall	   = vd.BaselineFall;
		_stressDurTime	   = vd.StressDurTime;
		_vpPitchRange	   = ((int64_t)vd.PitchRange << 16) / 100;
		_vpStressGain	   = ((int64_t)vd.StressGain << 16) * 3 / 2 / 100;
		_vibratoDepth1	   = ((int64_t)vd.VibratoDepth1Raw << 16) / 1000;
		_vibratoDepth2	   = ((int64_t)vd.VibratoDepth2Raw << 16) / 1000;
		int64_t vf	   = ((int64_t)vd.VibratoFreqRaw << 16) / 10;
		_vibratoFreq	   = (vf * 256) / 200;
		_vpIntonation	   = ((int64_t)vd.Intonation << 16) / 100;
		_voiceNaturalPitch = HzToPitch(vd.PitchHz);
		_vpUptalkAmt	   = vd.UptalkAmt;
		_vpBreakStrength   = vd.BreakStrength;
		_vpEmphasisBoost   = vd.EmphasisBoost;
		_vocalConfidence   = vd.VocalConfidence;

		_vpFujiPhraseAmp	     = vd.FujisakiPhraseAmpQ16;
		_vpFujiPrimaryAccentAmp	     = vd.FujisakiPrimaryAccentAmpQ16;
		_vpFujiHeadAccentAmp	     = vd.FujisakiHeadAccentAmpQ16;
		_vpFujiSecondaryAccentAmp    = vd.FujisakiSecondaryAccentAmpQ16;
		_vpFujiEmphaticAccentAmp     = vd.FujisakiEmphaticAccentAmpQ16;
		_vpFujiMonoAccentDurScalePct = vd.FujisakiMonoAccentDurScalePct;
		_vpFujiFinalDropPct	     = vd.FujisakiFinalDropPct;
	}

	// Public entry point.
	// Runs the full pipeline and returns a ClausePlan ready for SpeechRenderer.

	TempCppTools_ClausePlan AudioProcessor::Process(const std::vector<PhonemeToken>& tokens,
					   int16_t			    endPunctuation) {
		_endPunctuation = endPunctuation;
		_singing	= false;
		// a clause continues the sentence when the previous one ended on a comma or break
		if(_prevEndPunctuation == _Comma_ || _prevEndPunctuation == 0) {
			if(_clauseInSentence < 16) _clauseInSentence++;
		} else {
			_clauseInSentence = 0;
		}
		_prevEndPunctuation = endPunctuation;

		ClearBuffers((int32_t)tokens.size());
		InitRateParams();
		InitPitchParams();

		LoadPhonemes(tokens);
		FlagPhonBuf1();
		FillPhonBuf2();
		JapanesePitchAssign();
		PitchRaiseAndFall();
		ModDuration();
		StretchLastWordForTilde();
		CalcRampSteps();
		FillPitchBuf();
		StartNewPitchClause();
		InsertPlosiveRelease();
		InsertClusterVowel();

		return BuildClausePlan();
	}

	// Pipeline setup helpers

	void AudioProcessor::ClearBuffers(int32_t tokenCount) {
		// Size buffers to the actual clause length plus a safety margin:
		//   buf1:   raw phoneme slots  tokens + initial SIL + trailing SIL + lookahead writes
		//   buf2:   allophone output  2 buf1 to absorb insertions (glottal stop, plosive release)
		//   pitch:  prosody events  6 buf1, matching the historical kPitchBufSize ratio
		const int32_t buf1N  = tokenCount + 16;
		const int32_t buf2N  = tokenCount * 2 + 16;
		const int32_t pitchN = tokenCount * 6 + 16;

		// Limits replace the old static kPhonBuf_Red_Zone / (kPitchBufSize-1) guards.
		_phonBuf1Limit = buf1N - 10;
		_phonBuf2Limit = buf2N - 10;
		_pitchBufLimit = pitchN - 1;

		_phonBuf1.assign(buf1N, (int16_t)_SIL_);
		_phonCtrlBuf1.assign(buf1N, (int64_t)0);
		_userDurBuf1.assign(buf1N, (int32_t)kDur_One);
		_userPitchBuf1.assign(buf1N, (int16_t)0);
		_userNoteBuf1.assign(buf1N, (int16_t)0);
		_userRateBuf1.assign(buf1N, (int16_t)0);
		_aspirationBuf1.assign(buf1N, (uint8_t)0);
		_tiltBuf1.assign(buf1N, (uint8_t)0);
		_effortBuf1.assign(buf1N, (uint8_t)0);
		_vibDepthBuf1.assign(buf1N, (uint8_t)0);
		_vibRateBuf1.assign(buf1N, (uint8_t)0);
		_tremDepthBuf1.assign(buf1N, (uint8_t)0);
		_tremRateBuf1.assign(buf1N, (uint8_t)0);

		_phonBuf2.assign(buf2N, (int16_t)_SIL_);
		_phonCtrlBuf2.assign(buf2N, (int64_t)0);
		_userDurBuf2.assign(buf2N, (int32_t)kDur_One);
		_userPitchBuf2.assign(buf2N, (int16_t)0);
		_userNoteBuf2.assign(buf2N, (int16_t)0);
		_userRateBuf2.assign(buf2N, (int16_t)0);
		_aspirationBuf2.assign(buf2N, (uint8_t)0);
		_tiltBuf2.assign(buf2N, (uint8_t)0);
		_effortBuf2.assign(buf2N, (uint8_t)0);
		_vibDepthBuf2.assign(buf2N, (uint8_t)0);
		_vibRateBuf2.assign(buf2N, (uint8_t)0);
		_tremDepthBuf2.assign(buf2N, (uint8_t)0);
		_tremRateBuf2.assign(buf2N, (uint8_t)0);

		_durBuf.assign(buf2N, (int32_t)0);
		_pitchBufFreq.assign(pitchN, (int16_t)0);
		_pitchBufTime.assign(pitchN, (int16_t)0);
		_pitchBufFlags.assign(pitchN, (int16_t)0);
		_pitchBufDuration.assign(pitchN, (int16_t)0);
	}

	void AudioProcessor::InitRateParams() {
		if(_speechRate < kMinRate) {
			_speechRate = kMinRate;
		}
		// _rateRatio: how much to scale durations relative to the normal rate (16.16 fixed).
		_rateRatio = ((int64_t)kNormal_Speech_Rate << 16) / _speechRate;
		if(_speechRate <= kNormal_Speech_Rate) {
			// Linear below natural tempo.
			_rateRatioLowGain = _rateRatio;
		} else {
			// _rateRatioLowGain: compressed ratio used for the rate-sensitive part of durations
			// (phoneme intrinsic durations compress less than fixed additions at extreme speeds).
			int64_t denominator = (((_speechRate - kNormal_Speech_Rate) * (int64_t)(k1pct * 60)) >> 16) + kNormal_Speech_Rate;
			_rateRatioLowGain   = ((int64_t)kNormal_Speech_Rate << 16) / denominator;
			// Blend the compressed core ratio toward the linear ratio at high rates so
			// segment cores stop lagging the tempo (Janse et al. 2003).
			int32_t linFrac = RateLin_FracQ16(_speechRate);
			if(linFrac != 0) {
				_rateRatioLowGain += ((_rateRatio - _rateRatioLowGain) * linFrac) >> 16;
			}
		}
		_stressDuration = (int16_t)((_rateRatio * _stressDurTime) >> 16);
	}

	void AudioProcessor::InitPitchParams() {
		_vpBaselinePitch      = _voiceNaturalPitch;
		_baselineFallStart    = (int16_t)(kHZ_7 + _vpBaselineFall);
		_baselineFallEnd      = (int16_t)(kHZ_7 - _vpBaselineFall);
		_pitchClauseStartTime = (int16_t)(10 / kFrameTime);
	}

	int16_t AudioProcessor::HzToPitch(int16_t hz) {
		const int32_t ratioK = 2621;
		if(hz <= 0) {
			return 0;
		}
		int64_t freq, fk;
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
		int64_t ratio = ((freq - 400) * ratioK) >> 11;
		if(ratio < 0) {
			ratio = 0;
		}
		if(ratio >= (int64_t)Tables_kLogarithmBase2TableLength) {
			ratio = (int64_t)Tables_kLogarithmBase2TableLength - 1;
		}
		return (int16_t)(Tables_LogarithmBase2Table[ratio] + fk);
	}

	// Snapshots computed buffers and PitchState into a ClausePlan for minimal allocation replay.
	TempCppTools_ClausePlan AudioProcessor::BuildClausePlan() {
		int32_t count = _phonBuf2InIndex + 1; // +1 for lookahead SIL slot

		// Move the working buffers out instead of copying; ClearBuffers
		// re-assigns them at the start of the next Process() call.
		std::vector<int16_t> phonBuf	   = std::move(_phonBuf2);
		std::vector<int64_t> controls	   = std::move(_phonCtrlBuf2);
		std::vector<int32_t> durBuf	   = std::move(_durBuf);
		std::vector<int16_t> userPitchBuf  = std::move(_userPitchBuf2);
		std::vector<int16_t> userNoteBuf   = std::move(_userNoteBuf2);
		std::vector<uint8_t> aspirationBuf = std::move(_aspirationBuf2);
		std::vector<uint8_t> tiltBuf	   = std::move(_tiltBuf2);
		std::vector<uint8_t> effortBuf	   = std::move(_effortBuf2);
		std::vector<uint8_t> vibDepthBuf   = std::move(_vibDepthBuf2);
		std::vector<uint8_t> vibRateBuf	   = std::move(_vibRateBuf2);
		std::vector<uint8_t> tremDepthBuf  = std::move(_tremDepthBuf2);
		std::vector<uint8_t> tremRateBuf   = std::move(_tremRateBuf2);
		phonBuf.resize(count);
		controls.resize(count);
		durBuf.resize(count);
		userPitchBuf.resize(count);
		userNoteBuf.resize(count);
		aspirationBuf.resize(count);
		tiltBuf.resize(count);
		effortBuf.resize(count);
		vibDepthBuf.resize(count);
		vibRateBuf.resize(count);
		tremDepthBuf.resize(count);
		tremRateBuf.resize(count);

		int32_t		     pitchCount	   = _pitchBufInIndex + 1;
		std::vector<int16_t> pitchFreq	   = std::move(_pitchBufFreq);
		std::vector<int16_t> pitchTime	   = std::move(_pitchBufTime);
		std::vector<int16_t> pitchFlags	   = std::move(_pitchBufFlags);
		std::vector<int16_t> pitchDuration = std::move(_pitchBufDuration);
		pitchFreq.resize(pitchCount);
		pitchTime.resize(pitchCount);
		pitchFlags.resize(pitchCount);
		pitchDuration.resize(pitchCount);

		PitchState pitch;
		PitchState_Init(&pitch);
		pitch.NextPitchBufTime = pitchCount > 0 ? pitchTime[0] : (int16_t)0;
		pitch.PitchBufOutIndex = 0;
		pitch.CurPitchBufTime  = (int16_t)(_pitchClauseStartTime >> 1);

		pitch.PhonIndexTarg    = -1;
		pitch.TimeIntoPhonTarg = _pitchClauseStartTime;
		pitch.CurPhonDurCc     = 0;
		pitch.PhonDurDelay     = 0;

		pitch.PhonPitchOffset1 = 0;

		pitch.BaselineStartOffset = _baselineStartOffset;
		pitch.BaselineEndOffset	  = _baselineEndOffset;

		pitch.DownRampOffset = 0;
		pitch.DownRampStep   = (kMaxRamps > 0) ? _rampSteps[0] : 0;
		static_assert(kMaxRamps <= PitchState_kNumRampSteps, "ramp steps exceed PitchState storage");
		std::copy(_rampSteps, _rampSteps + kMaxRamps, pitch.RampSteps);
		pitch.CurRamp = _curRamp;

		pitch.VpIntonation    = _vpIntonation;
		pitch.VpPitchRange    = _vpPitchRange;
		pitch.VpBaselinePitch = _vpBaselinePitch;

		pitch.FujisakiPhraseAmpQ16	    = _vpFujiPhraseAmp;
		pitch.FujisakiPrimaryAccentAmpQ16   = _vpFujiPrimaryAccentAmp;
		pitch.FujisakiHeadAccentAmpQ16	    = _vpFujiHeadAccentAmp;
		pitch.FujisakiSecondaryAccentAmpQ16 = _vpFujiSecondaryAccentAmp;
		pitch.FujisakiEmphaticAccentAmpQ16  = _vpFujiEmphaticAccentAmp;
		pitch.FujisakiMonoAccentDurScalePct = _vpFujiMonoAccentDurScalePct;
		pitch.FujisakiFinalDropPct	    = _vpFujiFinalDropPct;
		pitch.ClauseInSentence		    = _clauseInSentence;

		pitch.VibratoDepth1 = _vibratoDepth1;
		pitch.VibratoDepth2 = _vibratoDepth2;
		pitch.VibratoFreq   = _vibratoFreq;
		pitch.VibratoPhase1 = 0;

		pitch.Singing		= (int16_t)(_singing ? 1 : 0);
		pitch.HzGlide		= 0;
		pitch.MusicalNoteActive = 0;
		pitch.PortamentoAccum	= 0;
		pitch.PortamentoStep	= 0;
		pitch.NewPortaTarget	= 0;
		pitch.NewSentence	= 1;
		pitch.SpeechRate	= _speechRate;

		return TempCppTools_MakePlan(
		    /*phonBufInIndex=*/_phonBuf2InIndex,
		    /*phonBuf=*/std::move(phonBuf),
		    /*controls=*/std::move(controls),
		    /*durBuf=*/std::move(durBuf),
		    /*userPitchBuf=*/std::move(userPitchBuf),
		    /*userNoteBuf=*/std::move(userNoteBuf),
		    /*aspirationBuf=*/std::move(aspirationBuf),
		    /*tiltBuf=*/std::move(tiltBuf),
		    /*effortBuf=*/std::move(effortBuf),
		    /*vibDepthBuf=*/std::move(vibDepthBuf),
		    /*vibRateBuf=*/std::move(vibRateBuf),
		    /*tremDepthBuf=*/std::move(tremDepthBuf),
		    /*tremRateBuf=*/std::move(tremRateBuf),
		    /*pitchBufInIndex=*/(uint32_t)_pitchBufInIndex,
		    /*pitchBufFreq=*/std::move(pitchFreq),
		    /*pitchBufTime=*/std::move(pitchTime),
		    /*pitchBufFlags=*/std::move(pitchFlags),
		    /*pitchBufDuration=*/std::move(pitchDuration),
		    /*pitch=*/pitch,
		    /*endPunctuation=*/_endPunctuation);
	}

	// ProcessSinging  zero-large-buffer path for singing segments.
	//
	// All tokens in a singing segment carry explicit timing (UserDur for the
	// note vowel) and pitch (UserNote), so the entire allophone, duration, and
	// pitch-contour pipeline can be bypassed.  The plan is built directly from
	// the token list, using the same slot layout as the full Process() path:
	//   slot 0          : initial SIL (1 frame, from ClearBuffers / LoadPhonemes)
	//   slots 1..n      : one entry per input token
	//   slot n+1        : lookahead SIL sentinel (for SpeechRenderer GP(index+1))
	//
	// Duration mirrors ModDuration's kSingingPhon branch exactly.
	// The pitch buffer is left empty; PitchInterpolator's singing branch uses
	// only _portamentoAccum and UserNote, never the pitch event queue.
	TempCppTools_ClausePlan AudioProcessor::ProcessSinging(const std::vector<PhonemeToken>& tokens) {
		const int32_t n	      = (int32_t)tokens.size();
		const int32_t count   = n + 2;	   // slot 0 = initial SIL, n tokens, terminal SIL
		const int32_t vecSize = count + 1; // +1 lookahead SIL sentinel

		std::vector<int16_t> phonBuf(vecSize, _SIL_);
		std::vector<int64_t> controls(vecSize, 0);
		std::vector<int32_t> durBuf(vecSize, 0);
		std::vector<int16_t> userPitchBuf(vecSize, 0);
		std::vector<int16_t> userNoteBuf(vecSize, 0);
		std::vector<uint8_t> aspirationBuf(vecSize, 0);
		std::vector<uint8_t> tiltBuf(vecSize, 0);
		std::vector<uint8_t> effortBuf(vecSize, 0);
		std::vector<uint8_t> vibDepthBuf(vecSize, 0);
		std::vector<uint8_t> vibRateBuf(vecSize, 0);
		std::vector<uint8_t> tremDepthBuf(vecSize, 0);
		std::vector<uint8_t> tremRateBuf(vecSize, 0);

		// Slot 0: initial SIL, always 1 frame (matches ModDuration line: _durBuf[0] = 1).
		durBuf[0] = 1;

		for(int32_t i = 0; i < n; i++) {
			const PhonemeToken& tok	 = tokens[i];
			const int32_t	    slot = i + 1;

			phonBuf[slot]	    = tok.Phon;
			controls[slot]	    = tok.Ctrl;
			userPitchBuf[slot]  = tok.UserPitch;
			userNoteBuf[slot]   = tok.UserNote;
			aspirationBuf[slot] = tok.Aspiration;
			tiltBuf[slot]	    = tok.Tilt;
			effortBuf[slot]	    = tok.Effort;
			vibDepthBuf[slot]   = tok.VibDepth;
			vibRateBuf[slot]    = tok.VibRate;
			tremDepthBuf[slot]  = tok.TremDepth;
			tremRateBuf[slot]   = tok.TremRate;

			// Duration mirrors ModDuration's kSingingPhon branch.
			// LoadPhonemes normalises UserDur=0 to kDur_One before passing to
			// ModDuration, so we do the same here.
			const int32_t userDur = tok.UserDur == 0 ? (int32_t)kDur_One : tok.UserDur;
			int32_t	      dd;

			if((tok.Ctrl & kSingingPhon) != 0) {
				if(tok.Phon == _SIL_ && (tok.Ctrl & kSingingDuration) == 0) {
					// SIL from unrecognised phoneme letter inside a note group.
					dd = 1;
				} else if((tok.Ctrl & kSingingDuration) != 0) {
					// Note-timed vowel: use the explicit duration directly (ms  frames).
					dd = userDur / kFrameTime;
					if(dd < 1) {
						dd = 1;
					}
				} else {
					// Consonant bracketing a note vowel: minimum duration.
					dd = Tables_GetMinimumDuration(tok.Phon) / kFrameTime;
					if(dd < 1) {
						dd = 1;
					}
				}
			} else if(tok.Phon == _SIL_) {
				// Non-kSingingPhon SIL (e.g. rest with pitch=0):
				// if kSingingDuration is set, honour the explicit millisecond count;
				// otherwise treat it as a 1-frame gap.
				if((tok.Ctrl & kSingingDuration) != 0) {
					dd = userDur / kFrameTime;
					if(dd < 1) {
						dd = 1;
					}
				} else {
					dd = 1;
				}
			} else {
				// Non-kSingingPhon consonant in singing context: minimum duration.
				dd = Tables_GetMinimumDuration(tok.Phon) / kFrameTime;
				if(dd < 1) {
					dd = 1;
				}
			}
			durBuf[slot] = dd;
		}
		// Terminal SIL so the final note's amplitude can ramp fully down to
		// silence (a gentle release) instead of being cut off at the note
		// boundary, plus a little trailing silence. kTerm_End makes
		// SpeechRenderer treat it as a clean clause end.
		{
			const int32_t kTailMs  = 150;
			const int32_t termSlot = n + 1;
			int32_t	      td       = kTailMs / kFrameTime;
			if(td < 1) {
				td = 1;
			}
			phonBuf[termSlot]  = _SIL_;
			controls[termSlot] = kSingingPhon | kSingingDuration | kTerm_End | kWord_End;
			durBuf[termSlot]   = td;
		}

		// Slots [count] and beyond stay SIL / 0 (already initialised).

		// PitchState for singing: portamento seeded at the voice's natural pitch.
		// The baseline fields are set for consistency even though the singing
		// branch of PitchInterpolator doesn't use them.
		PitchState pitch;
		PitchState_Init(&pitch);
		pitch.PhonIndexTarg	  = -1;
		pitch.BaselineStartOffset = (int16_t)(kHZ_7 + _vpBaselineFall);
		pitch.BaselineEndOffset	  = (int16_t)(kHZ_7 - _vpBaselineFall);
		pitch.VpIntonation	  = _vpIntonation;
		pitch.VpPitchRange	  = _vpPitchRange;
		pitch.VpBaselinePitch	  = _voiceNaturalPitch;
		pitch.VibratoDepth1	  = _vibratoDepth1;
		pitch.VibratoDepth2	  = _vibratoDepth2;
		pitch.VibratoFreq	  = _vibratoFreq;
		pitch.Singing		  = 1;
		pitch.NewSentence	  = 1;
		pitch.SpeechRate	  = _speechRate;
		std::fill(pitch.RampSteps, pitch.RampSteps + PitchState_kNumRampSteps, (int64_t)0);

		// Pitch buffer: empty  PitchInterpolator's singing branch uses only
		// UserNote / portamento state and never reads pitch events.
		// Pass a one-entry sentinel vector so the PitchBufTime[index] access
		// inside the collect-loop remains in bounds even if PitchBufInIndex were
		// erroneously non-zero.
		std::vector<int16_t> pitchSentinel(1, 0);

		return TempCppTools_MakePlan(
		    /*phonBufInIndex=*/count,
		    /*phonBuf=*/std::move(phonBuf),
		    /*controls=*/std::move(controls),
		    /*durBuf=*/std::move(durBuf),
		    /*userPitchBuf=*/std::move(userPitchBuf),
		    /*userNoteBuf=*/std::move(userNoteBuf),
		    /*aspirationBuf=*/std::move(aspirationBuf),
		    /*tiltBuf=*/std::move(tiltBuf),
		    /*effortBuf=*/std::move(effortBuf),
		    /*vibDepthBuf=*/std::move(vibDepthBuf),
		    /*vibRateBuf=*/std::move(vibRateBuf),
		    /*tremDepthBuf=*/std::move(tremDepthBuf),
		    /*tremRateBuf=*/std::move(tremRateBuf),
		    /*pitchBufInIndex=*/0,
		    /*pitchBufFreq=*/pitchSentinel,
		    /*pitchBufTime=*/pitchSentinel,
		    /*pitchBufFlags=*/pitchSentinel,
		    /*pitchBufDuration=*/std::move(pitchSentinel),
		    /*pitch=*/pitch,
		    /*endPunctuation=*/0);
	}

	// Inline helpers

	int16_t AudioProcessor::GetPhon2(int32_t i) {
		if(i < 0 || i >= _phonBuf2InIndex) {
			return _SIL_;
		}
		return _phonBuf2[i];
	}

	int64_t AudioProcessor::GetCtrl2(int32_t i) {
		if(i < 0 || i >= _phonBuf2InIndex) {
			return 0;
		}
		return _phonCtrlBuf2[i];
	}

	uint32_t AudioProcessor::GetPhonFlags1(int32_t i) {
		if(i < 0 || i >= _phonBuf1InIndex) {
			return 0;
		}
		return Tables_GetFeatureFlags(_phonBuf1[i]);
	}

	// LoadPhonemes

	void AudioProcessor::LoadPhonemes(const std::vector<PhonemeToken>& tokens) {
		// Slot 0 is the initial SIL which is already filled by ClearBuffers
		_phonBuf1InIndex = 1;

		for(const auto& tok : tokens) {
			if(_phonBuf1InIndex >= _phonBuf1Limit) {
				break;
			}
			_phonBuf1[_phonBuf1InIndex]	  = tok.Phon;
			_phonCtrlBuf1[_phonBuf1InIndex]	  = tok.Ctrl;
			_userPitchBuf1[_phonBuf1InIndex]  = tok.UserPitch;
			_userDurBuf1[_phonBuf1InIndex]	  = tok.UserDur == 0 ? (int32_t)kDur_One : tok.UserDur;
			_userNoteBuf1[_phonBuf1InIndex]	  = tok.UserNote;
			_userRateBuf1[_phonBuf1InIndex]	  = tok.UserRate;
			_aspirationBuf1[_phonBuf1InIndex] = tok.Aspiration;
			_tiltBuf1[_phonBuf1InIndex]	  = tok.Tilt;
			_effortBuf1[_phonBuf1InIndex]	  = tok.Effort;
			_vibDepthBuf1[_phonBuf1InIndex]	  = tok.VibDepth;
			_vibRateBuf1[_phonBuf1InIndex]	  = tok.VibRate;
			_tremDepthBuf1[_phonBuf1InIndex]  = tok.TremDepth;
			_tremRateBuf1[_phonBuf1InIndex]	  = tok.TremRate;
			if((tok.Ctrl & kSingingDuration) != 0) {
				_singing = true;
			}
			_phonBuf1InIndex++;
		}

		// Add trailing boundary SIL, but only if the last phoneme isn't already a
		// terminal SIL (sentence-final comma from FrontEnd). If one is already
		// there, upgrade its boundary type to match the sentence-ending punctuation.
		if(_phonBuf1InIndex < _phonBuf1Limit && _endPunctuation != 0) {
			int32_t bndType;
			if(_endPunctuation == _Period_) {
				bndType = kBND_Decl;
			} else if(_endPunctuation == _Quest_) {
				bndType = kBND_Quest;
			} else if(_endPunctuation == _Exclam_) {
				bndType = kBND_Emph;
			} else if(_endPunctuation == _Ellipsis_) {
				bndType = kBND_Ellipsis;
			} else {
				bndType = kBND_Pause;
			}
			int32_t lastIdx		  = _phonBuf1InIndex - 1;
			bool	lastIsSilBoundary = lastIdx >= 1 &&
						    _phonBuf1[lastIdx] == _SIL_ &&
						    (_phonCtrlBuf1[lastIdx] & kTerm_Bound) != 0;

			if(lastIsSilBoundary) {
				// Replace the existing boundary type with the sentence-final type
				_phonCtrlBuf1[lastIdx] = (_phonCtrlBuf1[lastIdx] & ~kSilenceTypeField) | ((int64_t)bndType << kSilenceTypeShift);
			} else {
				_phonCtrlBuf1[_phonBuf1InIndex] |= kTerm_Bound;
				_phonCtrlBuf1[_phonBuf1InIndex] |= ((int64_t)bndType << kSilenceTypeShift);
				// _phonBuf1[index] is already _SIL_ from ClearBuffers
				_phonBuf1InIndex++;
			}
		}

		// compute kWord_Initial_Consonant for each word.
		// Any boundary bit (kWord_Start, kTerm_Bound, kVerb_Start, kPrep_Start) resets
		// wordInitial=true. kWord_Start is on the first real phoneme of a word, so we
		// must NOT skip it, it may itself be a word-initial consonant. SIL phonemes
		// (sentence boundaries with kTerm_Bound) are skipped since they're not consonants.
		bool wordInitial = true;
		for(int32_t i = 1; i < _phonBuf1InIndex; i++) {
			int64_t ctrl = _phonCtrlBuf1[i];
			if((ctrl & kBoundryTypeField) != 0) {
				wordInitial = true;
			}
			if(_phonBuf1[i] == _SIL_) {
				continue;
			}
			uint32_t flags = GetPhonFlags1(i);
			if(wordInitial) {
				if((flags & kVowelF) != 0) {
					wordInitial = false;
				} else {
					_phonCtrlBuf1[i] |= kWord_Initial_Consonant;
				}
			}
		}
	}

	// Flag_PhonBuf_1

	void AudioProcessor::FlagPhonBuf1() {
		_isCompoundNoun = false;
		for(_scanIndex = 0; _scanIndex < _phonBuf1InIndex; _scanIndex++) {
			int64_t ctrl = _phonCtrlBuf1[_scanIndex];
			if((ctrl & kCompoundNoun) != 0) {
				_isCompoundNoun = true;
			} else if((ctrl & kBoundryTypeField) != 0) {
				_isCompoundNoun = false;
			}

			uint32_t phonFlags = GetPhonFlags1(_scanIndex);
			if((phonFlags & kVowelF) != 0) {
				MarkSyllable();
			}

			MarkBoundry();
		}
		MarkSyllableStart();
	}

	void AudioProcessor::MarkSyllable() {
		int64_t order = 0;

		// scan backward for another vowel in same word
		for(int32_t idx = _scanIndex - 1; idx > 0; idx--) {
			int64_t syl = _phonCtrlBuf1[idx] & kSyllableTypeField;
			if(syl >= kWord_End) {
				break;
			}
			uint32_t flags = GetPhonFlags1(idx);
			if((flags & kVowelF) != 0) {
				order = kLast_Syllable_In_Word;
				break;
			}
		}

		// scan forward for another vowel in same word
		for(int32_t idx = _scanIndex + 1; idx < _phonBuf1InIndex; idx++) {
			int64_t	 bnd   = _phonCtrlBuf1[idx] & kBoundryTypeField;
			uint32_t flags = GetPhonFlags1(idx);
			if(bnd != 0) {
				_phonCtrlBuf1[_scanIndex] |= order;
				break;
			}
			if((flags & kVowelF) != 0) {
				if(order == kLast_Syllable_In_Word) {
					order = kMid_Syllable_In_Word;
				} else if(order == 0) {
					order = kFirst_Syllable_In_Word;
				}
			}
		}
	}

	void AudioProcessor::MarkBoundry() {
		for(int32_t idx = _scanIndex + 1; idx < _phonBuf1InIndex; idx++) {
			int64_t	 bnd   = _phonCtrlBuf1[idx] & kBoundryTypeField;
			uint32_t flags = GetPhonFlags1(idx);
			if(bnd != 0) {
				int64_t boundType = 0;
				if((bnd & kTerm_Bound) != 0) {
					boundType |= kTerm_End | kWord_End;
				}
				if((bnd & kPrep_Start) != 0) {
					boundType |= kPrep_End | kWord_End;
				}
				if((bnd & kVerb_Start) != 0) {
					boundType |= kVerb_End | kWord_End;
				}
				if((bnd & kWord_Start) != 0) {
					boundType |= kWord_End;
				}
				_phonCtrlBuf1[_scanIndex] |= boundType;
				break;
			}
			if((flags & kVowelF) != 0) {
				break;
			}
		}
	}

	void AudioProcessor::MarkSyllableStart() {
		int32_t syllIdx = 0;
		int32_t idx	= 0;
		while(idx < _phonBuf1InIndex) {
			while(idx < _phonBuf1InIndex && _phonBuf1[idx] == _SIL_) {
				syllIdx++;
				idx++;
			}
			if(idx >= _phonBuf1InIndex) {
				break;
			}

			uint32_t flags = GetPhonFlags1(idx);
			if((flags & kVowelF) != 0) {
				_phonCtrlBuf1[syllIdx] |= kSyllable_Start;
				int64_t syllOrder = _phonCtrlBuf1[idx] & kSyllableOrderField;
				if(syllOrder == 0 || syllOrder == kLast_Syllable_In_Word) {
					idx	= FindNextWordBound(idx);
					syllIdx = idx;
				} else {
					// scan forward to next vowel counting consonants
					int32_t dist	 = -1;
					int32_t startIdx = idx;
					(void)startIdx;
					do {
						idx++;
						dist++;
						if(idx >= _phonBuf1InIndex) {
							goto SYLL_DONE;
						}
					} while((GetPhonFlags1(idx) & kVowelF) == 0);

					if(dist == 0) {
						syllIdx = idx;
					} else if(dist == 1) {
						idx--;
						syllIdx = idx;
					} else if(dist == 2) {
						int16_t p2 = _phonBuf1[idx - 1];
						int16_t p1 = _phonBuf1[idx - 2];
						if(IfConsonantCluster(p1, p2)) {
							idx -= 2;
						} else {
							idx--;
						}
						syllIdx = idx;
					} else if(dist == 3) {
						int16_t p2 = _phonBuf1[idx - 1];
						int16_t p1 = _phonBuf1[idx - 2];
						if(IfConsonantCluster(p1, p2)) {
							if(_phonBuf1[idx - 3] == _S_) {
								idx -= 3;
							} else {
								idx -= 2;
							}
						} else {
							idx--;
						}
						syllIdx = idx;
					} else {
						int16_t p1 = _phonBuf1[idx - dist];
						int16_t p2 = _phonBuf1[idx - dist + 1];
						if(IfConsonantCluster(p1, p2)) {
							idx -= dist - 2;
						} else {
							idx -= dist >> 1;
						}
						syllIdx = idx;
					}
				}
			} else {
				idx++;
			}
		}
	SYLL_DONE:;
	}

	int32_t AudioProcessor::FindNextWordBound(int32_t index) {
		for(int32_t i = index + 1; i < _phonBuf1InIndex; i++) {
			if((_phonCtrlBuf1[i] & (kBoundryTypeField | kWord_Start)) != 0) {
				return i;
			}
		}
		return _phonBuf1InIndex;
	}

	bool AudioProcessor::IfConsonantCluster(int16_t c1, int16_t c2) {
		if(c1 == _F_ && (c2 == _R_ || c2 == _L_)) {
			return true;
		}
		if(c1 == _V_ && (c2 == _R_ || c2 == _L_)) {
			return true;
		}
		if(c1 == _TH_ && (c2 == _R_ || c2 == _W_)) {
			return true;
		}
		if(c1 == _S_ && (c2 == _W_ || c2 == _L_ || c2 == _P_ || c2 == _T_ || c2 == _K_ || c2 == _M_ || c2 == _N_ || c2 == _F_)) {
			return true;
		}
		if(c1 == _SH_ && (c2 == _W_ || c2 == _L_ || c2 == _P_ || c2 == _T_ || c2 == _R_ || c2 == _M_ || c2 == _N_)) {
			return true;
		}
		if(c1 == _P_ && (c2 == _R_ || c2 == _L_)) {
			return true;
		}
		if(c1 == _B_ && (c2 == _R_ || c2 == _L_)) {
			return true;
		}
		if(c1 == _T_ && (c2 == _R_ || c2 == _W_)) {
			return true;
		}
		if(c1 == _D_ && (c2 == _R_ || c2 == _W_)) {
			return true;
		}
		if(c1 == _K_ && (c2 == _R_ || c2 == _L_ || c2 == _W_)) {
			return true;
		}
		if(c1 == _G_ && (c2 == _R_ || c2 == _L_ || c2 == _W_)) {
			return true;
		}
		return false;
	}

	// Applies allophone substitution rules to convert the canonical phoneme stream (PhonBuf1)
	// into the allophone stream (PhonBuf) used for synthesis. This is where context-sensitive
	// phonological rules are applied: syllabic consonant collapsing, flapping, glide insertion,
	// vowel assimilation, DH vowel harmony, and glottal stop insertion.
	//
	// CompiledLetterToSoundRules are applied in priority order. Many rules merge or delete the current phoneme
	// (delFwd=true) or insert an extra phoneme, so the output index (_phonBuf2InIndex) can
	// diverge from the input index (outIdx).
	void AudioProcessor::FillPhonBuf2() {
		_phonBuf2InIndex       = 0;
		int16_t lastStoredPhon = _SIL_;
		int16_t lastUserPitch  = 0;

		for(int32_t outIdx = 0; outIdx < _phonBuf1InIndex; outIdx++) {
			int16_t	 curPhon  = _phonBuf1[outIdx];
			int64_t	 curCtrl  = _phonCtrlBuf1[outIdx];

			// next
			int16_t nextPhon, next2Phon, next3Phon;
			int64_t nextCtrl, next2Ctrl;
			if(outIdx < _phonBuf1InIndex - 1) {
				nextPhon = _phonBuf1[outIdx + 1];
				nextCtrl = _phonCtrlBuf1[outIdx + 1];
			} else {
				nextPhon = _SIL_;
				nextCtrl = 0;
			}
			if(outIdx < _phonBuf1InIndex - 2) {
				next2Phon = _phonBuf1[outIdx + 2];
				next2Ctrl = _phonCtrlBuf1[outIdx + 2];
			} else {
				next2Phon = _SIL_;
				next2Ctrl = 0;
			}
			next3Phon = outIdx < _phonBuf1InIndex - 3 ? _phonBuf1[outIdx + 3] : static_cast<int16_t>(_SIL_);

			uint32_t nextFlags  = Tables_GetFeatureFlags(nextPhon);
			uint32_t next2Flags = Tables_GetFeatureFlags(next2Phon);
			(void)next2Flags;

			// prev
			int16_t prevPhon, prev2Phon, prev3Phon;
			int64_t prevCtrl;
			if(outIdx > 0) {
				prevPhon = _phonBuf1[outIdx - 1];
				prevCtrl = _phonCtrlBuf1[outIdx - 1];
			} else {
				prevPhon = _SIL_;
				prevCtrl = 0;
			}
			prev2Phon = outIdx > 1 ? _phonBuf1[outIdx - 2] : static_cast<int16_t>(_SIL_);
			prev3Phon = outIdx > 2 ? _phonBuf1[outIdx - 3] : static_cast<int16_t>(_SIL_);

			uint32_t prevFlags  = Tables_GetFeatureFlags(prevPhon);
			uint32_t prev2Flags = Tables_GetFeatureFlags(prev2Phon);
			uint32_t prev3Flags = Tables_GetFeatureFlags(prev3Phon);

			if(_phonBuf2InIndex == 0) {
				lastStoredPhon = _SIL_;
			} else {
				lastStoredPhon = _phonBuf2[_phonBuf2InIndex - 1];
			}
			uint32_t lastPhonFlags = Tables_GetFeatureFlags(lastStoredPhon);

			int16_t userPitch  = _userPitchBuf1[outIdx];
			int32_t userDur	   = _userDurBuf1[outIdx];
			int16_t userNote   = _userNoteBuf1[outIdx];
			int16_t userRate   = _userRateBuf1[outIdx];
			uint8_t aspiration = _aspirationBuf1[outIdx];
			uint8_t tilt	   = _tiltBuf1[outIdx];
			uint8_t effort	   = _effortBuf1[outIdx];
			uint8_t vibDepth   = _vibDepthBuf1[outIdx];
			uint8_t vibRate	   = _vibRateBuf1[outIdx];
			uint8_t tremDepth  = _tremDepthBuf1[outIdx];
			uint8_t tremRate   = _tremRateBuf1[outIdx];

			int16_t targetPhon = curPhon;
			bool	delFwd	   = false;
			bool	insertGlot = false;

			// Skip all allophone transformation rules for explicit singing/klattsch tokens.
			// These modes give the user direct phoneme control; any substitution would
			// override intended phoneme identity, pitch boundaries, and durations.
			bool isSinging = (curCtrl & kSingingPhon) != 0 || (prevCtrl & kSingingPhon) != 0;
			if(isSinging || (curCtrl & (kPortugueseWord | kSpanishWord)) != 0) {
				goto STUFF_BUFF;
			}

			// EN rule: IX+N -> EN (syllabic N). "button" IX N -> EN, collapses the schwa into the syllabic nasal
			// not applied when the stop before IX is B or G or when the stop is D preceded by a vowel
			if(!isSinging && curPhon == _N_ && prevPhon == _IX_ &&
			   (prevCtrl & kWord_Start) == 0) {
				if((prev2Flags & kPlosFricF) != 0 && prev2Phon != _B_ && prev2Phon != _G_) {
					if(!(prev2Phon == _D_ && (prev3Flags & kVowelF) != 0)) {
						_phonBuf2[_phonBuf2InIndex - 1] = _EN_;
						delFwd				= true;
					}
				}
			}

			// EL rule: AX/UH + L -> EL (syllabic L) in unstressed non-word-initial position.
			// "bottle" AX L -> EL; "petal" UH L -> EL.
			// skip when L is followed by a vowel
			if(!isSinging && curPhon == _L_ && (curCtrl & (kPrimOrEmphStress | kWord_Initial_Consonant)) == 0) {
				if((prevPhon == _AX_ || prevPhon == _UH_) && (nextFlags & kVowelF) == 0) {
					_phonBuf2[_phonBuf2InIndex - 1] = _EL_;
					delFwd				= true;
					goto STUFF_BUFF;
				}
			}

			// LX / RX rules: post-vocalic L and R in unstressed non-initial position become
			// dark-L (LX) and syllabic-R (RX). The R rule also merges vowel+R into a rhotic
			// vowel (UR, OR, AR, ER, IR, XR) so the resulting segment has a single set of formant targets.
			if(!isSinging &&
			   (curCtrl & (kPrimOrEmphStress | kWord_Initial_Consonant)) == 0 &&
			   (prevFlags & kVowel1F) != 0) {
				if(curPhon == _L_ && ((nextFlags & kVowelF) == 0 ||
						      Tables_GetForwardRank(nextPhon) >= Tables_kBackR)) {
					targetPhon = _LX_;
				} else if(curPhon == _R_) {
					targetPhon = _RX_;
					if(prevPhon == _UW_ || prevPhon == _UH_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _UR_;
						delFwd				= true;
					} else if(prevPhon == _AO_ || prevPhon == _OW_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _OR_;
						delFwd				= true;
					} else if(prevPhon == _AA_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _AR_;
						delFwd				= true;
					} else if(prevPhon == _AH_ || prevPhon == _AX_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _ER_;
						delFwd				= true;
					} else if(prevPhon == _IH_ || prevPhon == _IY_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _IR_;
						delFwd				= true;
					} else if(prevPhon == _AE_ || prevPhon == _EH_ || prevPhon == _EY_) {
						_phonBuf2[_phonBuf2InIndex - 1] = _XR_;
						delFwd				= true;
					}
				}
			}

			// DHAH -> DHIY rule, "the" before a vowel is said as "thee", but before a consonant is "thuh"
			if((nextFlags & kVowelF) != 0 && (curPhon == _AH_ || curPhon == _AX_) &&
			   (curCtrl & kSyllableTypeField) >= kWord_End && prevPhon == _DH_ &&
			   (prevCtrl & kWord_Initial_Consonant) != 0) {
				targetPhon = _IY_;
			}

			// unstressed "to" before a consonant reduces to "tuh", stressed "two"/"too" keep UW
			if(curPhon == _UW_ && prevPhon == _T_ && (prevCtrl & kWord_Initial_Consonant) != 0 &&
			   (curCtrl & kSyllableTypeField) >= kWord_End && (curCtrl & kPrimOrEmphStress) == 0 &&
			   (nextFlags & kVowelF) == 0 && nextPhon != _SIL_) {
				targetPhon = _AX_;
			}

			// EHnd -> AEnd rule: stressed "end" is commonly realized as [AEnd] in connected speech.
			if(curPhon == _SIL_ && nextPhon == _EH_ && next2Phon == _N_ &&
			   next3Phon == _D_ && (nextCtrl & kPrimOrEmphStress) != 0) {
				_phonBuf1[outIdx + 1] = _AE_;
				nextPhon	      = _AE_;
				nextFlags	      = Tables_GetFeatureFlags(_AE_);
			}

			// glottal stop before stressed vowel-initial word, after sound like "see' Ann", "seem' able"
			// unstressed words link instead, a glottal there read as an extra stop like "pot of"
			if((curCtrl & kJapaneseMora) == 0 && curPhon != _SIL_ && (nextFlags & kVowelF) != 0 &&
			   (nextCtrl & kWord_Start) != 0 && (nextCtrl & kPrimOrEmphStress) != 0) {
				insertGlot = true;
			}

			// D -> JH before YU or Y (yod coalescence): "did you" -> "did-JHoo".
			// Only applies in unstressed context; stressed YU keeps the D separate.
			if((nextPhon == _YU_ || nextPhon == _Y_) && (nextCtrl & kPrimOrEmphStress) == 0) {
				if(curPhon == _D_) {
					targetPhon = _JH_;
					goto STUFF_BUFF;
				}
			}

			// word final T before T word is held and released into glottal stop like "sheet' to"
			// after obstruent the first release is the only cue like "parked truck"
			if(curPhon == _T_ && nextPhon == _T_ && (nextCtrl & kWord_Start) != 0 &&
			   (prevFlags & (kPlosFricF | kNasalF)) == 0) {
				insertGlot = true;
			}

			// T rules: glottalization and flap selection.
			if(curPhon == _T_) {
				// tUH -> tUW
				if(nextPhon == _UW_ && (nextCtrl & kSyllableTypeField) >= kWord_End &&
				   (curCtrl & kPrimOrEmphStress) == 0 &&
				   (next2Phon == _SIL_ || (Tables_GetFeatureFlags(next2Phon) & kVowelF) != 0)) {
					_phonBuf1[outIdx + 1] = _UW_;
				} else {
					// Glottalize t before l or DH
					if(nextPhon == _L_ || nextPhon == _DH_) {
						goto SUB_T_GLOT;
					} else if((curCtrl & kSyllableTypeField) >= kWord_End) { // At word end before sonorant/h

						if(((nextFlags & kSonorConsonF) != 0 && nextPhon != _EN_) || nextPhon == _HH_) {
							goto SUB_T_GLOT;
						}
					} else if(nextPhon == _EN_ || (nextPhon == _IX_ && next2Phon == _N_)) {
						goto SUB_T_GLOT;
					}
					goto SKIP_T_GLOT;
				SUB_T_GLOT:
					targetPhon = _TX_;
					goto STUFF_BUFF;
				SKIP_T_GLOT:;
				}
			}

			// Flapping: T or D -> DX (alveolar tap) between a sonorant and a vowel in
			// unstressed position. "butter" T -> DX, "ladder" D -> DX. Not triggered
			// before syllabic N (to avoid collapsing the burst into the nasal onset).
			if(curPhon == _D_ || curPhon == _T_) {
				// Don't flap before syllabic n
				if(nextPhon == _IX_ && next2Phon == _N_) {
					if(curPhon == _T_) {
						goto SKIP_FLAP;
					}
					if((prevFlags & kVowelF) == 0) {
						goto SKIP_FLAP;
					}
				}

				// word final T and D keep their closure and burst across word boundary
				if((nextFlags & kVowelF) != 0 && (nextCtrl & kWord_Start) == 0 &&
				   (lastPhonFlags & kSonorantF) != 0 && (lastPhonFlags & kNasalF) == 0) {
					if((curCtrl & kPrimOrEmphStress) == 0) {
						if((curCtrl & kWord_Initial_Consonant) != 0) {
							if(nextPhon == _AX_ || nextPhon == _IX_ || nextPhon == _UH_) {
								targetPhon = _DX_;
							}
						} else if(curPhon == _T_) {
							// T flap rules
							if(nextPhon == _OW_) {
								if((_phonCtrlBuf2[_phonBuf2InIndex - 1] & kStressField) != 0 &&
								   (next2Phon != _R_ || (next2Ctrl & kWord_Initial_Consonant) != 0)) {
									targetPhon = _DX_;
								}
							} else if((nextPhon == _AH_ || nextPhon == _AX_) &&
								  next2Phon == _R_ && (nextCtrl & kPrimaryStress) == 0) {
								if((curCtrl & kWord_Initial_Consonant) == 0 && (nextCtrl & kPrimaryStress) == 0) {
									targetPhon = _DX_;
								}
							} else if(nextPhon == _ER_) {
								if((curCtrl & kWord_Initial_Consonant) == 0) {
									targetPhon = _DX_;
								}
							} else if((nextPhon == _AX_ || nextPhon == _IY_ || nextPhon == _IX_ || nextPhon == _EL_) && (next2Phon != _R_ || (next2Ctrl & kWord_Initial_Consonant) != 0) && (nextCtrl & kPrimaryStress) == 0) {
								targetPhon = _DX_;
							}
						} else { // curPhon == _D_
							if(nextPhon == _OW_) {
								if((_phonCtrlBuf2[_phonBuf2InIndex - 1] & kStressField) != 0) {
									targetPhon = _DX_;
								}
							} else if(nextPhon == _AX_ || nextPhon == _IY_ || nextPhon == _IX_ ||
								  nextPhon == _EL_ || nextPhon == _ER_ || nextPhon == _IH_ ||
								  nextPhon == _AH_ || nextPhon == _AA_) {
								targetPhon = _DX_;
							}
						}
					}
				}
			}
		SKIP_FLAP:

			// H deletion (Hertz 1982 rule 9): non-word-initial HH before an unstressed vowel
			// is typically elided in connected speech ("tell him" -> "tell-im").
			// Never applies to Japanese: every mora's /h/ is phonemic regardless of position.
			if(curPhon == _HH_ && (curCtrl & kWord_Initial_Consonant) == 0 && (curCtrl & kJapaneseMora) == 0 && (nextFlags & kVowelF) != 0 && (nextCtrl & kPrimOrEmphStress) == 0) {
				delFwd = true;
				goto STUFF_BUFF;
			}

		STUFF_BUFF:
			if(!delFwd) {
				_phonBuf2[_phonBuf2InIndex]	  = targetPhon;
				_phonCtrlBuf2[_phonBuf2InIndex]	  = curCtrl;
				_userPitchBuf2[_phonBuf2InIndex]  = (int16_t)(userPitch + lastUserPitch);
				_userDurBuf2[_phonBuf2InIndex]	  = userDur;
				_userNoteBuf2[_phonBuf2InIndex]	  = userNote;
				_userRateBuf2[_phonBuf2InIndex]	  = userRate;
				_aspirationBuf2[_phonBuf2InIndex] = aspiration;
				_tiltBuf2[_phonBuf2InIndex]	  = tilt;
				_effortBuf2[_phonBuf2InIndex]	  = effort;
				_vibDepthBuf2[_phonBuf2InIndex]	  = vibDepth;
				_vibRateBuf2[_phonBuf2InIndex]	  = vibRate;
				_tremDepthBuf2[_phonBuf2InIndex]  = tremDepth;
				_tremRateBuf2[_phonBuf2InIndex]	  = tremRate;

				if(_phonBuf2InIndex < _phonBuf2Limit) {
					_phonBuf2InIndex++;
				}
			} else {
				_userPitchBuf2[_phonBuf2InIndex - 1] += userPitch;
				if(userDur != kDur_One) {
					_userDurBuf2[_phonBuf2InIndex - 1] = userDur;
				}
				if(userRate != 0) {
					_userRateBuf2[_phonBuf2InIndex - 1] = userRate;
				}

				if(aspiration > 0) {
					_aspirationBuf2[_phonBuf2InIndex - 1] = aspiration;
				}
				if(tilt > 0) {
					_tiltBuf2[_phonBuf2InIndex - 1] = tilt;
				}
				if(effort > 0) {
					_effortBuf2[_phonBuf2InIndex - 1] = effort;
				}
				if(vibDepth > 0) {
					_vibDepthBuf2[_phonBuf2InIndex - 1] = vibDepth;
				}
				if(vibRate > 0) {
					_vibRateBuf2[_phonBuf2InIndex - 1] = vibRate;
				}
				if(tremDepth > 0) {
					_tremDepthBuf2[_phonBuf2InIndex - 1] = tremDepth;
				}
				if(tremRate > 0) {
					_tremRateBuf2[_phonBuf2InIndex - 1] = tremRate;
				}

				if((curCtrl & kSyllable_Start) != 0) {
					_phonCtrlBuf1[outIdx + 1] |= kSyllable_Start;
				}
			}
			if(insertGlot) {
				_phonBuf2[_phonBuf2InIndex]	  = _QX_;
				_phonCtrlBuf2[_phonBuf2InIndex]	  = 0;
				_userPitchBuf2[_phonBuf2InIndex]  = _userPitchBuf2[_phonBuf2InIndex - 1];
				_userDurBuf2[_phonBuf2InIndex]	  = kDur_One;
				_userNoteBuf2[_phonBuf2InIndex]	  = 0;
				_userRateBuf2[_phonBuf2InIndex]	  = 0;
				_aspirationBuf2[_phonBuf2InIndex] = aspiration;
				_tiltBuf2[_phonBuf2InIndex]	  = tilt;
				_effortBuf2[_phonBuf2InIndex]	  = effort;
				_vibDepthBuf2[_phonBuf2InIndex]	  = vibDepth;
				_vibRateBuf2[_phonBuf2InIndex]	  = vibRate;
				_tremDepthBuf2[_phonBuf2InIndex]  = tremDepth;
				_tremRateBuf2[_phonBuf2InIndex]	  = tremRate;

				if(_phonBuf2InIndex < _phonBuf2Limit) {
					_phonBuf2InIndex++;
				}
			}

			lastUserPitch += userPitch;
		}
	}

	// Per-class duration balance applied on top of the Klatt/Hertz rules.
	enum Manner { kVoicedStop, kVoicelessStop, kVoicedFric, kVoicelessFric, kFlap, kVoicedAffricate, kVoicelessAffricate, kNasal, kLiquid, kGlide, kNoManner };

	static Manner MannerOf(int16_t p) {
		p = (int16_t)Tables_Analog(p);
		if(p == _DX_) return kFlap;
		if(p >= _F_ && p <= _HH_) return (Tables_GetFeatureFlags(p) & kVoicedF) != 0 ? kVoicedFric : kVoicelessFric;
		if(p == _CH_) return kVoicelessAffricate;
		if(p == _JH_) return kVoicedAffricate;
		if(p == _B_ || p == _D_ || p == _G_ || p == _DD_) return kVoicedStop;
		if(p == _P_ || p == _T_ || p == _K_ || p == _TX_) return kVoicelessStop;
		if(p >= _M_ && p <= _NG_) return kNasal;
		if(p == _R_ || p == _L_ || p == _RX_ || p == _LX_) return kLiquid;
		if(p == _W_ || p == _Y_) return kGlide;
		return kNoManner;
	}

	static int32_t StressOf(int64_t ctrl) {
		return (ctrl & kPrimOrEmphStress) != 0 ? 2 : (ctrl & kSecondaryStress) != 0 ? 1 : 0;
	}

	bool AudioProcessor::SilentAt(int32_t i) {
		return GetPhon2(i) == _SIL_;
	}

	bool AudioProcessor::VowelAt(int32_t i) {
		int16_t p = (int16_t)Tables_Analog(GetPhon2(i));
		return (p >= _IY_ && p <= _UR_) || p == _EL_ || p == _EN_ || (p >= _PT_AA_ && p <= _PT_UWN_);
	}

	bool AudioProcessor::WordStartAt(int32_t i) {
		return !SilentAt(i) && ((GetCtrl2(i) & kWord_Start) != 0 || SilentAt(i - 1));
	}

	// Length of an English segment at the normal rate, a log sum of context factors (van Santen 1992, 1994).
	// Fitted to four readers and the earlier Klatt rules, negative when a sound has no entry.
	double AudioProcessor::EnglishDurationMs(int32_t i) {
		const bool   vowel  = VowelAt(i);
		const Manner manner = vowel ? kNoManner : MannerOf(GetPhon2(i));
		if(!vowel && manner == kNoManner) {
			return -1.0;
		}

		// the word
		int32_t first = i, last = i;
		while(!WordStartAt(first)) first--;
		while(!SilentAt(last + 1) && !WordStartAt(last + 1)) last++;
		int32_t vowels = 0, after = 0;
		int64_t wordCtrl = 0;
		for(int32_t k = first; k <= last; k++) {
			wordCtrl |= GetCtrl2(k);
			if(VowelAt(k)) {
				vowels++;
				after += k > i ? 1 : 0;
			}
		}
		const int32_t wordType = (wordCtrl & kContent_Word) != 0 ? 0 : (wordCtrl & kPronounWord) != 0 ? 1 : 2;

		// distance to the pause, the last rhyme starts at its vowel
		int32_t toPause = 0;
		for(int32_t k = i + 1; !SilentAt(k); k++) {
			toPause += VowelAt(k) ? 1 : 0;
		}
		bool afterVowel = vowel;
		for(int32_t k = i - 1; !afterVowel && !SilentAt(k); k--) {
			afterVowel = VowelAt(k);
		}
		const bool    rhyme   = toPause == 0 && afterVowel;
		const int32_t phrase  = rhyme ? 2 : toPause == 1 ? 1 : 0;
		const bool    start   = WordStartAt(i);
		const bool    prevV   = VowelAt(i - 1);
		const bool    nextV   = VowelAt(i + 1);
		const bool    nextNew = WordStartAt(i + 1);

		if(vowel && GetPhon2(i) >= _PT_AA_) {
			return PortugueseVowelMs(GetPhon2(i), StressOf(GetCtrl2(i)) != 0, phrase, toPause);
		}
		if(vowel) {
			int32_t before = start ? (SilentAt(i - 1) ? 0 : prevV ? 1 : 2) : prevV ? 3 : 4 + (int32_t)MannerOf(GetPhon2(i - 1));
			if(!start && !prevV && MannerOf(GetPhon2(i - 1)) == kNoManner) {
				before = 2;
			}
			const bool closed = !SilentAt(i + 1) && !nextV && !nextNew;
			int32_t	   follow;
			if(SilentAt(i + 1)) {
				follow = 1;
			} else if(nextNew) {
				follow = nextV ? 2 : 0;
			} else if(nextV) {
				follow = 3;
			} else {
				const Manner m = MannerOf(GetPhon2(i + 1));
				follow	       = m == kNoManner ? 0 : 4 + (int32_t)m;
				if((m == kNasal || m == kLiquid) && !SilentAt(i + 2) && !WordStartAt(i + 2) && !VowelAt(i + 2)) {
					const Manner m2 = MannerOf(GetPhon2(i + 2));
					const bool   hard = m2 == kVoicelessStop || m2 == kVoicelessFric || m2 == kVoicelessAffricate;
					if(hard || m2 == kVoicedStop || m2 == kVoicedFric || m2 == kVoicedAffricate) {
						follow = 14 + (m == kLiquid ? 2 : 0) + (hard ? 0 : 1);
					}
				}
			}
			const int32_t stress = StressOf(GetCtrl2(i));
			const int32_t sum    = Tables_VowelDuration[GetPhon2(i)][wordType][stress] +
					    Tables_VowelDurationStress[wordType][stress][vowels == 1 ? 1 : 0] + Tables_VowelDurationBefore[before] +
					    Tables_VowelDurationSyllable[std::min(after, (int32_t)2)][closed ? 1 : 0] + Tables_VowelDurationAfter[phrase][follow];
			return std::exp(Tables_kVowelDurationBase + sum * 0.01);
		}

		static const int8_t kGroup[8] = {0, 0, 1, 1, 2, 3, 4, 5};
		const bool	    end	      = SilentAt(i + 1) || nextNew;
		const int32_t	    place     = start ? (nextV ? 0 : 1) : end ? (prevV ? 2 : 3) : prevV ? (nextV ? 4 : 5) : (nextV ? 6 : 7);
		const int32_t	    group     = kGroup[place];
		const Manner	    nextM     = MannerOf(GetPhon2(i + 1));
		const Manner	    prevM     = MannerOf(GetPhon2(i - 1));
		int32_t		    next      = 0;
		if(!SilentAt(i + 1)) {
			next = (nextNew ? 12 : 1) + (nextV ? 0 : nextM == kNoManner ? 0 : 1 + (int32_t)nextM);
		}
		const int32_t prev = prevV ? 3 : start ? (SilentAt(i - 1) ? 0 : 2) : prevM == kNoManner ? 2 : 4 + (int32_t)prevM;
		int32_t	      stressPrev = 0, stressNext = 0;
		for(int32_t k = i - 1; !SilentAt(k); k--) {
			if(VowelAt(k)) {
				stressPrev = StressOf(GetCtrl2(k));
				break;
			}
		}
		for(int32_t k = i + 1; !SilentAt(k); k++) {
			if(VowelAt(k)) {
				stressNext = StressOf(GetCtrl2(k));
				break;
			}
		}
		const int32_t sum = Tables_ConsonantDuration[GetPhon2(i) - _M_][place] + Tables_ConsonantDurationAfter[group][next] +
				    Tables_ConsonantDurationBefore[group][prev] + Tables_ConsonantDurationStress[group][stressNext][stressPrev] +
				    Tables_ConsonantDurationPhrase[phrase][rhyme ? 1 : 0][manner] + Tables_ConsonantDurationWord[wordType];
		return std::exp(Tables_kConsonantDurationBase + sum * 0.01);
	}

	// intrinsic length times stress, nasality and nearness to pause
	double AudioProcessor::PortugueseVowelMs(int16_t phon, bool stressed, int32_t phrase, int32_t toPause) {
		constexpr double kUn = 57.2, kSt = 72.6, kFin = 1.6, kFinU = 1.3, kNas = 1.2;
		// Spanish is syllable timed, stress adds only about 11 ms (Ortega-Llebaria and Prieto 2011)
		constexpr double kUnEs = 62.0, kStEs = 70.0;
		const bool	 es	   = phon >= _ES_AA_;
		double		 intrinsic = 1.0;
		if(phon == _PT_AA_ || phon == _PT_AXN_ || phon == _ES_AA_) {
			intrinsic = 1.1;
		} else if(phon == _PT_IY_ || phon == _PT_UW_ || phon == _PT_IYN_ || phon == _PT_UWN_ || phon == _ES_IY_ || phon == _ES_UW_) {
			intrinsic = 0.95;
		} else if(phon == _PT_AX_ || phon == _PT_IH_ || phon == _PT_UH_) {
			intrinsic = 0.85;
		}
		double ms = (stressed ? (es ? kStEs : kSt) : (es ? kUnEs : kUn)) * intrinsic;
		if(phon >= _PT_AXN_ && phon <= _PT_UWN_) {
			ms *= kNas;
		}
		if(stressed && toPause <= 1 && phrase > 0) {
			ms *= kFin; // last stressed vowel before pause
		} else if(!stressed && phrase == 2) {
			ms *= kFinU; // post-tonic vowel at pause
		}
		return ms;
	}

	void AudioProcessor::ModDuration() {
		_durBuf[0] = 1; // initial SIL = 5ms (1 frame)

		const bool    timeline	     = UseRateTimeline();
		const int64_t savedRateRatio = _rateRatio;
		const int64_t savedLowGain   = _rateRatioLowGain;
		if(timeline) {
			_rateRatio	  = 65536;
			_rateRatioLowGain = 65536;
		}

		bool emphatic = false;
		for(int32_t i = 1; i < _phonBuf2InIndex; i++) {
			int16_t	 curPhon    = GetPhon2(i);
			int64_t	 curCtrl    = GetCtrl2(i);
			uint32_t curFlags   = Tables_GetFeatureFlags(curPhon);
			bool	 curIsVowel = (curFlags & kVowelF) != 0;

			// Singing duration
			if((curCtrl & kSingingPhon) != 0) {
				if(curPhon == _SIL_ && (curCtrl & kSingingDuration) == 0) {
					// A SIL inside a singing phoneme group (from an unrecognised phoneme letter) must not insert a full 200 ms pause - give it one frame.
					_durBuf[i] = 1;
				} else if((curCtrl & kSingingDuration) != 0) {
					// Note-timed vowels use exact user duration
					int32_t dd = _userDurBuf2[i] / kFrameTime;
					if(dd < 1) {
						dd = 1;
					}
					_durBuf[i] = dd;
				} else {
					// Consonants before/after the note vowel use minimum duration
					// so consonants are brief and the vowel sustains the note.
					int32_t dd = Tables_GetMinimumDuration(curPhon) / kFrameTime;
					if(dd < 1) {
						dd = 1;
					}
					_durBuf[i] = dd;
				}
				continue;
			}

			// Japanese mora-timed duration (Port et al. 1987)
			if((curCtrl & kJapaneseMora) != 0) {
				int32_t targetMs = _userDurBuf2[i];
				if(_speechRate != kMora_Speech_Rate) {
					targetMs = (int32_t)((targetMs * kMora_Speech_Rate) / _speechRate);
				}
				int32_t d  = targetMs / kFrameTime;
				_durBuf[i] = std::max(d, (int32_t)1);
				continue;
			}

			// Pause insertion
			if(curPhon == _SIL_ && (curCtrl & kSingingDuration) == 0) {
				int32_t tempS	= (int32_t)((curCtrl & kSilenceTypeField) >> kSilenceTypeShift);
				int32_t durHold = tempS != 0
						      ? Tables_BoundaryDurationTable[std::min(tempS, (int32_t)Tables_kBoundaryDurationTableLength - 1)]
						      : 200;

				if(tempS == kBND_Pause && (_phonCtrlBuf2[i - 1] & kSpanishWord) != 0) {
					// Spanish comma pause runs about half the English one
					durHold = durHold / 2;
				}
				durHold = (int32_t)((durHold * _rateRatio) >> 16);

				if(!_singing && (curCtrl & kSilenceDuration) != 0) {
					durHold = _userNoteBuf2[i];
				}

				if(durHold < 10) {
					durHold = 10;
				}
				{
					int32_t d = (durHold * _userDurBuf2[i]) >> kDurStepRes;
					d /= kFrameTime;
					if(curPhon != _SIL_ && d < 8 / kFrameTime) {
						d = 8 / kFrameTime;
					}
					_durBuf[i] = std::max(d, (int32_t)1);
					continue;
				}
			}

			// emphasis runs to the end of its syllable
			if((curCtrl & kWord_Initial_Consonant) != 0 || (curIsVowel && (curCtrl & kStressField) != kEmphaticStress)) {
				emphatic = false;
			}
			if((curCtrl & kStressField) == kEmphaticStress) {
				emphatic = true;
			}
			int32_t emphasis = emphatic ? (curIsVowel ? 60 : 20) : 0;

			// Pronoun emphasis lengthening (VocalConfidence, VoiceData).
			// Applies only to the vowel portion so consonant onsets stay crisp.
			if(_vocalConfidence > 0 && (curCtrl & kPronounWord) != 0 && curIsVowel) {
				emphasis += _vocalConfidence * 40 / 100;
			}

			// Rate change (Klatt 1979).
			{
				int16_t rateVal = _userRateBuf2[i];
				if(rateVal != 0) {
					_speechRate = rateVal;
					InitRateParams();
				}
			}

			{
				double ms = EnglishDurationMs(i);
				if(ms < 0.0) {
					ms = Tables_GetMinimumDuration(curPhon);
				}
				if((_phonCtrlBuf2[i] & kPortugueseWord) != 0 && !VowelAt(i) && curPhon != _PT_DX_ && curPhon != _PT_YN_ && curPhon != _PT_WN_ && curPhon != _PT_KH_) {
					// Portuguese consonant scale per manner, in Manner order
					static const int16_t kPct[] = {100, 87, 108, 85, 100, 100, 100, 88, 65, 80, 100};
					ms = ms * kPct[MannerOf(curPhon)] / 100.0;
				}
				// tap before a consonant holds a contact and release, trill about three closures, affricate room for its closure
				if(curPhon == _ES_R_ && !VowelAt(i + 1)) {
					ms += 20.0;
				} else if(curPhon == _ES_RR_) {
					ms *= 3.0;
				} else if(curPhon == _ES_CH_) {
					ms *= 1.6;
				}
				if(_speechRate != kNormal_Speech_Rate) {
					ms	 = ms * _rateRatioLowGain / 65536.0;
					emphasis = (int32_t)((emphasis * _rateRatio) >> 16);
				}
				int32_t durHold = (int32_t)(ms + kFrameTime * 0.5) + emphasis;

				int32_t d = (durHold * _userDurBuf2[i]) >> kDurStepRes;
				d /= kFrameTime;
				if(curPhon != _SIL_ && d < 8 / kFrameTime) {
					d = 1;
				}
				// 35 ms stop floor.
				if((curFlags & kStopF) != 0 && curPhon != _TX_ && curPhon != _DX_ &&
				   d < 35 / kFrameTime) {
					d = 35 / kFrameTime;
				}
				// 20 ms vowel floor.
				if((curFlags & kVowelF) != 0 && d < 20 / kFrameTime) {
					d = 20 / kFrameTime;
				}
				// Per-class floor after rate scaling: keep sonorant consonants above
				// one frame so their formant target still registers at extreme rate.
				// Stops and bursts are meant to stay brief and are left alone.
				if((curFlags & kSonorConsonF) != 0 && d < kMinSonorantFrames) {
					d = kMinSonorantFrames;
				}
				_durBuf[i] = std::max(d, (int32_t)1);
			}
		}

		_rateRatio	  = savedRateRatio;
		_rateRatioLowGain = savedLowGain;
		ApplyRateTimeline();
	}

	bool AudioProcessor::UseRateTimeline() {
		if(_singing || _speechRate <= kNormal_Speech_Rate) {
			return false;
		}
		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			if((_phonCtrlBuf2[i] & (kSingingPhon | kJapaneseMora)) != 0) {
				return false;
			}
			if(_userRateBuf2[i] != 0) {
				return false;
			}
		}
		return true;
	}

	void AudioProcessor::ApplyRateTimeline() {
		if(!UseRateTimeline()) {
			return;
		}

		int32_t speechFrames = 0;
		int32_t pauseFrames  = 0;
		int32_t pauseCount   = 0;
		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			if(_phonBuf2[i] == _SIL_) {
				pauseFrames += _durBuf[i];
				pauseCount++;
			} else {
				speechFrames += _durBuf[i];
			}
		}
		if(speechFrames <= 0) {
			return;
		}

		const int64_t ratioQ16 = ((int64_t)kNormal_Speech_Rate << 16) / _speechRate;
		// Pauses take one further rate^-0.5 squeeze, so the words gain that time.
		const int64_t pauseKeepQ16 = (ratioQ16 * RateLin_PauseKeepQ16(_speechRate)) >> 16;
		int32_t	      pauseAfter   = (int32_t)(((int64_t)pauseFrames * pauseKeepQ16) >> 16);
		if(pauseAfter < pauseCount) {
			pauseAfter = pauseCount; // a frame each, so clause breaks stay audible
		}

		int32_t length = (int32_t)(((int64_t)(speechFrames + pauseFrames) * ratioQ16) >> 16);
		if(length <= pauseAfter) {
			length = pauseAfter + 1;
		}
		const int32_t speechAfter = length - pauseAfter;

		// Rescale each group against its running total, so integer rounding cannot
		// drift the clause away from the pace that was asked for.
		auto rescale = [this](bool pauses, int32_t target, int32_t source) {
			if(source <= 0) {
				return;
			}
			int32_t seen = 0, done = 0;
			for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
				if((_phonBuf2[i] == _SIL_) != pauses) {
					continue;
				}
				seen += _durBuf[i];
				int32_t want = (int32_t)(((int64_t)seen * target) / source);
				_durBuf[i]   = std::max(want - done, (int32_t)1);
				done	     = want;
			}
		};
		rescale(true, pauseAfter, pauseFrames);
		rescale(false, speechAfter, speechFrames);
	}

	// Heiban (flat) default for Japanese mora-timed clauses:
	// mora 1 is low, mora 2 onward is high, pitch falls at the clause boundary.
	// Clauses are silence-delimited spans where all tokens carry kJapaneseMora.
	void AudioProcessor::JapanesePitchAssign() {
		int32_t vowelIdx[64];
		int32_t vowelCount = 0;
		bool	inJp	   = false;
		bool	assigned   = false; // the parser already knows the accents

		auto flushClause = [&]() {
			if(inJp && vowelCount > 0 && !assigned) {
				if(vowelCount >= 2) {
					_phonCtrlBuf2[vowelIdx[1]] |= kPitchRise;
				}
				_phonCtrlBuf2[vowelIdx[vowelCount - 1]] |= kPitchFall;
			}
			vowelCount = 0;
			inJp	   = false;
			assigned   = false;
		};

		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			int64_t	 curCtrl  = _phonCtrlBuf2[i];
			uint32_t curFlags = Tables_GetFeatureFlags(_phonBuf2[i]);

			if((curCtrl & kSilenceTypeField) != 0) {
				flushClause();
				continue;
			}

			if((curCtrl & kJapaneseMora) != 0) {
				inJp		   = true;
				if((curCtrl & (kPitchRise | kPitchFall)) != 0) assigned = true;
				bool isPitchBearer = (curFlags & kVowelF) != 0 ||
						     _phonBuf2[i] == (int16_t)_N_;
				if(isPitchBearer && vowelCount < 64) {
					vowelIdx[vowelCount++] = i;
				}
			} else {
				flushClause();
			}
		}
		flushClause();
	}

	// Assigns rise/fall pitch markers to vowels in the phoneme buffer.
	// The first stressed vowel in the clause starts the nuclear rise.
	// The last stressed vowel (or final vowel if none stressed) gets the nuclear fall.
	// Content-word vowels in the head get kPitchRise1; function words get kPitchFall1.
	// These markers are consumed by FillPitchBuf to place accent events.
	void AudioProcessor::PitchRaiseAndFall() {
		const int32_t kFallen = 0, kRaised = 1, kStart = 2, kFinished = 3;

		int32_t pState = kStart, lastState = kStart;
		int32_t wdIndex = 0, firstWord = 0, lastWord = 0;
		int64_t wdType[64];
		int32_t savedWdIndex = 0, savedFirstWord = 0, savedLastWord = 0;

		for(int32_t index = 0; index < _phonBuf2InIndex; index++) {
			int16_t	 curPhon  = _phonBuf2[index];
			int64_t	 curCtrl  = _phonCtrlBuf2[index];
			uint32_t curFlags = Tables_GetFeatureFlags(curPhon);

			if((curCtrl & kSilenceTypeField) != 0) {
				pState	    = kStart;
				wdIndex	    = 0;
				firstWord   = 0;
				lastWord    = 0;
				lastState   = kStart;
				continue;
			}

			if((curCtrl & kJapaneseMora) != 0) continue;

			if(pState == kRaised && (curCtrl & kBoundryTypeField) == kWord_Start) {
				// Function words carry no head accent (Taylor 2000: accents mark content words).
				wdType[wdIndex] = (curCtrl & kContent_Word) != 0 ? kPitchRise1 : 0;
				if(wdIndex < 63) {
					wdIndex++;
				}
				lastWord    = index;
				if(lastState == kStart && pState == kRaised) {
					lastState = kRaised;
					firstWord = index;
				}
			}

			if((curFlags & kVowelF) != 0) {
				if(pState == kStart) {
					if(CountVowelsTillBoundry(kTerm_End, index) == 0) {
						_phonCtrlBuf2[index] |= kPitchFall;
						pState = kFinished;
					} else if((curCtrl & kPrimOrEmphStress) != 0 &&
						  CountStressVowelsTillBoundry(kTerm_End, index) == 0) {
						_phonCtrlBuf2[index] |= kPitchFall;
						pState = kFinished;
					} else if((curCtrl & kIsStressed) != 0 &&
						  CountStressVowelsTillBoundry(kTerm_End, index) == 0 &&
						  CountAnyStressVowelsTillBoundry(kTerm_End, index) == 0) {
						// No primary stress anywhere: default nucleus is the last stressed vowel.
						_phonCtrlBuf2[index] |= kPitchFall;
						pState = kFinished;
					} else if((curCtrl & kIsStressed) != 0) {
						_phonCtrlBuf2[index] |= kPitchRise;
						// Primary stress implies content word (function primaries are demoted),
						// so the first accentable word also gets a head accent event.
						if((curCtrl & kPrimOrEmphStress) != 0) {
							_phonCtrlBuf2[index] |= kPitchRise1;
						}
						pState = kRaised;
					}
				} else if(pState == kRaised) {
					if(CountVowelsTillBoundry(kTerm_End, index) == 0) {
						_phonCtrlBuf2[index] |= kPitchFall;
						pState	       = kFallen;
						savedWdIndex   = wdIndex;
						savedFirstWord = firstWord;
						savedLastWord  = lastWord;
					} else if((curCtrl & kPrimOrEmphStress) != 0 &&
						  CountStressVowelsTillBoundry(kTerm_End, index) == 0) {
						_phonCtrlBuf2[index] |= kPitchFall;
						pState	       = kFallen;
						savedWdIndex   = wdIndex;
						savedFirstWord = firstWord;
						savedLastWord  = lastWord;
					} else if((curCtrl & kIsStressed) != 0 &&
						  CountStressVowelsTillBoundry(kTerm_End, index) == 0 &&
						  CountAnyStressVowelsTillBoundry(kTerm_End, index) == 0) {
						// No primary stress anywhere: default nucleus is the last stressed vowel.
						_phonCtrlBuf2[index] |= kPitchFall;
						pState	       = kFallen;
						savedWdIndex   = wdIndex;
						savedFirstWord = firstWord;
						savedLastWord  = lastWord;
					}
				}
			}
		}

		savedWdIndex -= 1;
		if(savedWdIndex >= 1) {
			bool	action = false;
			int32_t wi     = 0;
			for(int32_t index = savedFirstWord; index < savedLastWord; index++) {
				int16_t	 curPhon  = _phonBuf2[index];
				int64_t	 curCtrl  = _phonCtrlBuf2[index];
				uint32_t curFlags = Tables_GetFeatureFlags(curPhon);

				if((curCtrl & kJapaneseMora) != 0) continue;

				if((curCtrl & kBoundryTypeField) == kWord_Start) {
					action = true;
				}

				if((curFlags & kVowelF) != 0 && action) {
					if(!AnyStressVowelsRemain(index)) {
						action = false;
						if(wi < savedWdIndex && (curCtrl & kIsStressed) != 0) {
							_phonCtrlBuf2[index] |= wdType[wi];
						}
						wi++;
					}
				}
			}
		}
	}

	int32_t AudioProcessor::CountVowelsTillBoundry(int64_t boundary, int32_t curIndex) {
		int32_t count = 0;
		for(int32_t i = curIndex; i < _phonBuf2InIndex; i++) {
			if(i != curIndex && (PhonemeFeatureFlagsSafe(_phonBuf2[i]) & kVowelF) != 0) {
				count++;
			}
			if((_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
				break;
			}
		}
		return count;
	}

	int32_t AudioProcessor::CountStressVowelsTillBoundry(int64_t boundary, int32_t curIndex) {
		int32_t count = 0;
		for(int32_t i = curIndex; i < _phonBuf2InIndex; i++) {
			if(i != curIndex &&
			   (_phonCtrlBuf2[i] & kPrimOrEmphStress) != 0 &&
			   (PhonemeFeatureFlagsSafe(_phonBuf2[i]) & kVowelF) != 0) {
				count++;
			}
			if((_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
				break;
			}
		}
		return count;
	}

	int32_t AudioProcessor::CountAnyStressVowelsTillBoundry(int64_t boundary, int32_t curIndex) {
		int32_t count = 0;
		for(int32_t i = curIndex; i < _phonBuf2InIndex; i++) {
			if(i != curIndex &&
			   (_phonCtrlBuf2[i] & kIsStressed) != 0 &&
			   (PhonemeFeatureFlagsSafe(_phonBuf2[i]) & kVowelF) != 0) {
				count++;
			}
			if((_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
				break;
			}
		}
		return count;
	}

	bool AudioProcessor::AnyStressVowelsRemain(int32_t curIndex) {
		for(int32_t i = curIndex + 1; i < _phonBuf2InIndex; i++) {
			if((_phonCtrlBuf2[i] & kBoundryTypeField) == kWord_Start) {
				break;
			}
			if((_phonCtrlBuf2[i] & kPrimOrEmphStress) != 0 &&
			   (PhonemeFeatureFlagsSafe(_phonBuf2[i]) & kVowelF) != 0) {
				return true;
			}
		}
		return false;
	}

	uint32_t AudioProcessor::PhonemeFeatureFlagsSafe(int16_t p) {
		return Tables_GetFeatureFlags(p);
	}

	// Calc_Ramp_Steps

	void AudioProcessor::CalcRampSteps() {
		const int32_t kRampMode = 0;
		int32_t	      rampIndex = 0, mode = kRampMode, accum = 1;

		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			int64_t curCtrl	   = GetCtrl2(i);
			int64_t curSylType = curCtrl & kSyllableTypeField;
			int32_t curDur	   = _durBuf[i];

			if(mode == kRampMode) {
				if((curCtrl & kSilenceTypeField) != 0 || (curSylType & kTerm_End) != 0) {
					int64_t step = ((int64_t)(_baselineFallStart - _baselineFallEnd) << 16) / accum;
					if((curSylType & kTerm_End) != 0) {
						if(_endPunctuation == _Comma_ || _endPunctuation == _Quest_ ||
						   _endPunctuation == _Tilde_ || _endPunctuation == _Ellipsis_) {
							step >>= 1;
						}
					}
					if(rampIndex < kMaxRamps) {
						_rampSteps[rampIndex++] = step;
					}
					accum = 1;
				} else {
					accum += curDur;
				}
			}
		}

		_curRamp = 0;
	}

	// Fill_Pitch_Buf - prosody event generation.
	//
	// Events carry (amplitude, duration); PitchInterpolator maps them
	// to Fujisaki phrase/accent/boundary commands.
	//
	// Nuclear accent (kPitchRise / kPitchFall):
	//   kPitchRise marks the start of the nuclear region; no F0 event fires on this vowel.
	//   kPitchFall carries the full nuclear accent as a single event.
	//   English declaratives: peak-targeting nuclear hat (H* shape).
	//   English questions: near-level nuclear before the rising boundary tone.
	//   Japanese: one event per accent phrase, held from kPitchRise to kPitchFall.
	//
	// Pre-nuclear head (kPitchRise1 / kPitchFall1):
	//   Smaller accent events on stressed vowels in the pre-nuclear region.
	//
	// Stress accent (kPrimOrEmphStress):
	//   Upward excursion at each stressed syllable.
	//
	// Boundary tones (at kTerm_End):
	//   Rising or falling boundary, stored as a pitch offset (kPitchBoundry_Flg).

	void AudioProcessor::FillPitchBuf() {
		bool pitchIsFallen    = true;
		_pitchBufInIndex      = 0;
		int32_t stressCounter = 0;
		int32_t curBaseline   = 0;
		_pitchTimeOffset      = 0;
		_lastEventTime	      = 0;

		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			int16_t	 curPhon    = GetPhon2(i);
			int64_t	 curCtrl    = GetCtrl2(i);
			uint32_t curFlags   = Tables_GetFeatureFlags(curPhon);
			int64_t	 curStress  = curCtrl & kStressField;
			int64_t	 curSylType = curCtrl & kSyllableTypeField;
			int32_t	 curDur	    = _durBuf[i];

			int64_t prevCtrl = GetCtrl2(i - 1);

			// Phrase reset after silence - resets the baseline accumulator in PitchInterpolator.
			if(((prevCtrl & kSilenceTypeField) >> kSilenceTypeShift) != 0) {
				int16_t resetAmt = (int16_t)((0 - curBaseline) * _vpBreakStrength / 50);
				StorePitchEvent(resetAmt, 0, 0, kPhraseReset);
				curBaseline += resetAmt;
				pitchIsFallen = true;
			}

			bool isVowelSlot = (curFlags & kVowelF) != 0 ||
					   ((curCtrl & kJapaneseMora) != 0 && (curPhon == _N_ || (curCtrl & (kPitchRise | kPitchFall)) != 0));
			if(isVowelSlot) {
				// NUCLEAR RISE - marks the start of the nuclear region.
				// English: no separate event; the nuclear accent fires as a single H* event
				// at the kPitchFall vowel below (Taylor 2000 single-event-per-nucleus model).
				if((curCtrl & kPitchRise) != 0 && pitchIsFallen) {
					if((curCtrl & kJapaneseMora) != 0) {
						// one command held to the end of the vowel before the drop
						int32_t held = curDur;
						for(int32_t k = i; k + 1 < _phonBuf2InIndex && (GetCtrl2(k) & kPitchFall) == 0; k++) {
							held += _durBuf[k + 1];
						}
						// no other accent before the next pause means the phrase ends at it
						int16_t flags = kPitchRiseFall_Flg | kPitchJapanese_Flg | kPitchPrePause_Flg;
						for(int32_t k = i + 1; k < _phonBuf2InIndex && GetPhon2(k) != _SIL_; k++) {
							if((GetCtrl2(k) & kPitchRise) != 0) {
								flags &= ~kPitchPrePause_Flg;
								break;
							}
						}
						StorePitchEvent(_vpRiseAmt, (int16_t)held, kJapaneseAccentOnset, flags);
						curBaseline += _vpRiseAmt;
					}
					pitchIsFallen = false;
				}

				// STRESS ACCENT (emphatic only)
				// Per Taylor 2000, all F0 movement comes from assigned accents (nuclear/head).
				// Primary-stressed but unaccented syllables have no F0 event.
				// Only emphatic stress (user-commanded, e.g. ALL CAPS) fires an accent event.
				if(curStress == kEmphaticStress &&
				   (curCtrl & (kPitchRise | kPitchFall | kPitchRise1 | kPitchFall1)) == 0) {
					int16_t pitchT = (int16_t)(kHZ_28 + (_vpEmphasisBoost * kHZ_14 / 100));

					switch(stressCounter) {
						case 0:
							pitchT += kHZ_10;
							break;
						case 1:
							pitchT += kHZ_9;
							break;
						case 2:
							pitchT += kHZ_6;
							break;
						case 3:
							pitchT += kHZ_4;
							break;
						default:
							break;
					}

					if(_endPunctuation == _Quest_ || _endPunctuation == _Tilde_) {
						pitchT >>= 1;
					}

					int16_t timeT = (curSylType & kTerm_End) != 0
							    ? (int16_t)((-60) / kFrameTime)
							    : (int16_t)0;

					// exclamations widen accents, intonation not pressure
					int32_t stressGain = (_endPunctuation == _Exclam_) ? _vpStressGain * 3 / 2 : _vpStressGain;
					pitchT		   = (int16_t)((stressGain * pitchT) >> 16);

					// Stress accent: brief rise-fall, amplitude pitchT
					StorePitchEvent(pitchT, curDur, timeT, kPitchStress_Flg);
					stressCounter++;
				}

				// NUCLEAR FALL
				if((curCtrl & kPitchFall) != 0) {
					// Nuclear depth comes from clause type, not nucleus position (Taylor 2000):
					// a mid-clause nucleus falls as far as a clause-final one.
					int16_t fallAmt;
					if((curSylType & kTerm_End) == 0 && (curSylType & kVerb_End) != 0) {
						fallAmt = 0;
					} else {
						if(_endPunctuation == _Comma_) {
							// Continuation: moderate fall, boundary rise supplies the L-H%.
							fallAmt = (int16_t)(0 - kHZ_12);
						} else if(_endPunctuation == _Period_) {
							fallAmt = (int16_t)(0 - kHZ_20);
						} else if(_endPunctuation == _Quest_) {
							fallAmt = (int16_t)(0 - kHZ_7);
						} else if(_endPunctuation == _Exclam_) {
							fallAmt = (int16_t)(0 - kHZ_20);
						} else if(_endPunctuation == _Tilde_) {
							fallAmt = (int16_t)(0 - kHZ_4);
						} else if(_endPunctuation == _Ellipsis_) {
							fallAmt = (int16_t)(0 - kHZ_14);
						} else {
							fallAmt = (int16_t)(0 - kHZ_12);
						}
						if(_endPunctuation == _Period_ || _endPunctuation == _Exclam_) {
							fallAmt += (int16_t)(_vpUptalkAmt * (kHZ_20 + kHZ_4) / 100);
						}
					}

					// English: peak-targeting nuclear hat. The event rises to the same
					// absolute peak line as the head accents (RiseAmt1) and plunges to
					// an absolute floor of fallAmt below the baseline (MITalk Tune A
					// constant terminal value). amp encodes 2*peak+floor.
					if((curCtrl & kJapaneseMora) != 0) {
						fallAmt = (int16_t)(0 - _vpRiseAmt);
					} else {
						int16_t floorDepth = (int16_t)((int64_t)_vpAssertiveness * (0 - fallAmt) >> 16);
						fallAmt = (int16_t)(0 - floorDepth);
					}
					curBaseline += fallAmt;
					pitchIsFallen = true;
				}

				// PRONOUN ACCENT: mild rise-fall on pronoun vowels, scaled by VocalConfidence.
				// Fires regardless of stress - confident speakers mark I/you/he/she/it/we/they
				// with a subtle peak even when unstressed.
				if(_vocalConfidence > 0 && (curCtrl & kPronounWord) != 0 &&
				   (curCtrl & (kPitchRise | kPitchFall | kPitchRise1 | kPitchFall1)) == 0) {
					int16_t pronounAmt = (int16_t)(kHZ_10 * _vocalConfidence / 100);
					if(pronounAmt > 0) {
						StorePitchEvent(pronounAmt, curDur, (int16_t)(curDur / 2), kPitchStress_Flg);
					}
				}

				// BOUNDARY TONES (question, tilde, comma).
				// Stored as pitch-offset targets (kPitchBoundry_Flg), not F0 excursions.
				// PitchInterpolator accumulates them into _punctOffset and adds the offset
				// directly to the pitch target - the same mechanism as the original IIR path.
				// Multiple events per clause let the offset ramp across the vowel duration;
				// the last event before the boundary wins and persists until phrase reset.
				if((curSylType & kTerm_End) != 0 &&
				   (_endPunctuation == _Comma_ || _endPunctuation == _Quest_ || _endPunctuation == _Tilde_)) {
					if(_endPunctuation == _Quest_) {
						// low start, then the rise lands at 3/4 of the final vowel so it is heard on voicing rather than on a trailing voiceless consonant
						StorePitchEvent(kQuestRiseStart, 0, 0, kPitchBoundry_Flg);
						StorePitchEvent(kQuestRiseEnd, 0, (int16_t)(curDur * 3 / 4), kPitchBoundry_Flg);
					} else if(_endPunctuation == _Tilde_) {
						StorePitchEvent(kHZ_7, 0, 0, kPitchBoundry_Flg);
						StorePitchEvent(kHZ_18, 0, (int16_t)(curDur * 2 / 5), kPitchBoundry_Flg);
						StorePitchEvent(kHZ_4, 0, curDur, kPitchBoundry_Flg);
					} else if((curCtrl & kJapaneseMora) != 0) {
						StorePitchEvent(kContRiseStart, 0, 0, kPitchBoundry_Flg);
						StorePitchEvent(kContRiseEnd, 0, curDur, kPitchBoundry_Flg);
					}
				}
			}

			_pitchTimeOffset += curDur;
		}
	}

	// Stores one prosody event into the pitch buffer.
	//
	// amplitude: A_event in pitch units (positive = excursion upward from baseline)
	// duration:  total event duration in frames
	// time:      frame offset relative to current phoneme start (may be negative for early placement)
	// flags:     kPitchRiseFall_Flg, kPitchStress_Flg, kPitchBoundry_Flg, kPhraseReset, etc.
	void AudioProcessor::StorePitchEvent(int16_t amplitude, int32_t duration, int16_t time, int16_t flags) {
		int32_t absTime = _pitchTimeOffset + time;
		int32_t relTime = absTime - _lastEventTime;
		// Clamp early events without rewinding the clock, so later events keep their timing.
		if(relTime < 0) relTime = 0;
		_pitchBufTime[_pitchBufInIndex] = (int16_t)relTime;
		_lastEventTime += relTime;
		_pitchBufFreq[_pitchBufInIndex]	    = amplitude;
		_pitchBufDuration[_pitchBufInIndex] = (int16_t)std::min(duration, (int32_t)INT16_MAX);
		_pitchBufFlags[_pitchBufInIndex]    = flags;
		if(_pitchBufInIndex < _pitchBufLimit) {
			_pitchBufInIndex++;
		}
	}

	// StartNew_PitchClause

	void AudioProcessor::StartNewPitchClause() {
		_baselineStartOffset = _baselineFallStart;
		_baselineEndOffset   = _baselineFallEnd;
	}

	void AudioProcessor::StretchLastWordForTilde() {
		int32_t pct = _endPunctuation == _Tilde_      ? 110
			      : _endPunctuation == _Ellipsis_ ? 125
							      : 0;
		if(pct == 0) {
			return;
		}

		int32_t end = _phonBuf2InIndex - 1;
		while(end > 0 && _phonBuf2[end] == _SIL_) {
			end--;
		}

		int32_t start = 0;
		for(int32_t i = end; i >= 0; i--) {
			if((_phonCtrlBuf2[i] & kBoundryTypeField) == kWord_Start) {
				start = i;
				break;
			}
		}

		for(int32_t i = start; i <= end; i++) {
			_durBuf[i] = std::max((int32_t)1, (_durBuf[i] * pct + 50) / 100);
		}
	}

	void AudioProcessor::InsertPlosiveRelease() {
		if(_singing) {
			return;
		}
		for(int32_t i = 0; i < _phonBuf2InIndex; i++) {
			int16_t cur  = _phonBuf2[i];
			int16_t next = i + 1 < _phonBuf2InIndex ? _phonBuf2[i + 1] : static_cast<int16_t>(_SIL_);
			if(next != _SIL_) {
				continue;
			}

			uint32_t curFlags = Tables_GetFeatureFlags(cur);
			if((curFlags & kHasReleaseF) == 0 || (curFlags & kNasalF) != 0) {
				continue;
			}
			if(_phonBuf2InIndex >= _phonBuf2Limit) {
				break;
			}

			for(int32_t k = _phonBuf2InIndex; k > i + 1; k--) {
				_phonBuf2[k]	  = _phonBuf2[k - 1];
				_phonCtrlBuf2[k]  = _phonCtrlBuf2[k - 1];
				_durBuf[k]	  = _durBuf[k - 1];
				_userPitchBuf2[k] = _userPitchBuf2[k - 1];
				_userDurBuf2[k]	  = _userDurBuf2[k - 1];
				_userNoteBuf2[k]  = _userNoteBuf2[k - 1];
				_userRateBuf2[k]  = _userRateBuf2[k - 1];
			}
			_phonBuf2InIndex++;

			int16_t	 prevPhon     = i > 0 ? _phonBuf2[i - 1] : static_cast<int16_t>(_SIL_);
			uint32_t prevFlags    = Tables_GetFeatureFlags(prevPhon);
			bool	 useIX	      = (cur == _T_ || cur == _D_) || ((prevFlags & kFrontF) != 0);
			_phonBuf2[i + 1]      = useIX ? _IX_ : _AX_;
			_phonCtrlBuf2[i + 1]  = _phonCtrlBuf2[i] | kPlosive_Release;
			_durBuf[i + 1]	      = 10 / kFrameTime;
			_userPitchBuf2[i + 1] = _userPitchBuf2[i];
			_userDurBuf2[i + 1]   = kDur_One;
			_userNoteBuf2[i + 1]  = 0;
			_userRateBuf2[i + 1]  = 0;

			i++;
		}
	}

	// Portuguese obstruent + tap clusters get brief vowel before tap with quality of vowel after it.
	// Without it tap falls inside release and is not heard.
	void AudioProcessor::InsertClusterVowel() {
		if(_singing) {
			return;
		}
		for(int32_t i = 0; i + 2 < _phonBuf2InIndex; i++) {
			int16_t cur = _phonBuf2[i];
			if(_phonBuf2[i + 1] != _PT_DX_ || (_phonCtrlBuf2[i + 1] & kPortugueseWord) == 0) {
				continue;
			}
			if(cur != _P_ && cur != _B_ && cur != _T_ && cur != _D_ && cur != _K_ && cur != _G_ && cur != _F_ && cur != _V_) {
				continue;
			}
			int16_t vow = _phonBuf2[i + 2];
			if((Tables_GetFeatureFlags(vow) & kVowelF) == 0 || _phonBuf2InIndex >= _phonBuf2Limit) {
				continue;
			}
			for(int32_t k = _phonBuf2InIndex; k > i + 1; k--) {
				_phonBuf2[k]	  = _phonBuf2[k - 1];
				_phonCtrlBuf2[k]  = _phonCtrlBuf2[k - 1];
				_durBuf[k]	  = _durBuf[k - 1];
				_userPitchBuf2[k] = _userPitchBuf2[k - 1];
				_userDurBuf2[k]	  = _userDurBuf2[k - 1];
				_userNoteBuf2[k]  = _userNoteBuf2[k - 1];
				_userRateBuf2[k]  = _userRateBuf2[k - 1];
			}
			_phonBuf2InIndex++;
			_phonBuf2[i + 1]      = vow;
			_phonCtrlBuf2[i + 1]  = _phonCtrlBuf2[i + 2];
			_durBuf[i + 1]	      = kClusterVowelMs / kFrameTime;
			_userPitchBuf2[i + 1] = _userPitchBuf2[i + 2];
			_userDurBuf2[i + 1]   = kDur_One;
			_userNoteBuf2[i + 1]  = 0;
			_userRateBuf2[i + 1]  = 0;
			i += 2;
		}
		// coda tap is released into short schwa before next consonant or pause (carta, falar)
		for(int32_t i = 1; i < _phonBuf2InIndex; i++) {
			if(_phonBuf2[i] != _PT_DX_ || (_phonCtrlBuf2[i] & kPortugueseWord) == 0) {
				continue;
			}
			if((Tables_GetFeatureFlags(_phonBuf2[i - 1]) & kVowelF) == 0) {
				continue;
			}
			int16_t next = i + 1 < _phonBuf2InIndex ? _phonBuf2[i + 1] : static_cast<int16_t>(_SIL_);
			if(next != _SIL_ && (Tables_GetFeatureFlags(next) & kVowelF) != 0) {
				continue;
			}
			if(_phonBuf2InIndex >= _phonBuf2Limit) {
				break;
			}
			for(int32_t k = _phonBuf2InIndex; k > i + 1; k--) {
				_phonBuf2[k]	  = _phonBuf2[k - 1];
				_phonCtrlBuf2[k]  = _phonCtrlBuf2[k - 1];
				_durBuf[k]	  = _durBuf[k - 1];
				_userPitchBuf2[k] = _userPitchBuf2[k - 1];
				_userDurBuf2[k]	  = _userDurBuf2[k - 1];
				_userNoteBuf2[k]  = _userNoteBuf2[k - 1];
				_userRateBuf2[k]  = _userRateBuf2[k - 1];
			}
			_phonBuf2InIndex++;
			_phonBuf2[i + 1]      = _PT_AX_;
			_phonCtrlBuf2[i + 1]  = _phonCtrlBuf2[i] & ~(int64_t)(kWord_Start | kSyllable_Start);
			_durBuf[i + 1]	      = kCodaVowelMs / kFrameTime;
			_userPitchBuf2[i + 1] = _userPitchBuf2[i];
			_userDurBuf2[i + 1]   = kDur_One;
			_userNoteBuf2[i + 1]  = 0;
			_userRateBuf2[i + 1]  = 0;
			i++;
		}
	}

} // namespace KonTalk
