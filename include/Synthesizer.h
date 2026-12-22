#ifndef SHARPVOX_SYNTHESIZER_H
#define SHARPVOX_SYNTHESIZER_H

// Fixed-point Klatt (1980) formant synthesizer.
// All per-sample IIR operations and modulation use integer arithmetic.
// Coefficient computation (Calc_Pole_Coefficients) still uses float at frame
// boundaries  that's negligible cost and keeps the math exact.
//
// Numeric formats:
//   Coefficients (A/B/C): int32_t Q15  (float * 32768)
//   Delay taps:           int32_t Q0   (raw integers; signal magnitudes are large
//                                       enough that sub-1.0 fractional precision
//                                       is below the -85 dB noise floor)
//   Amplitude state:      int32_t Q8   (float * 256, for smooth per-sample step)
//   Modulation params:    int32_t Q8   (VibDepth/Rate, TremRate) or Q15 (TremDepth/Asp/Tilt)
//   Pink noise state:     int32_t Q15  (small values  50 max  1.6M, fits int32_t)
//   Vibrato/tremolo phase: uint32_t [0, 1<<17) = [0, 2)
//   Sin LUT:              int16_t Q15, 512 entries

#include "IdentityProfiles.h"
#include "Frame.h" // Frame + pitch helpers

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define Synthesizer_kMaxBandWidth ((int32_t)1225)
#define Synthesizer_kPrecision	  ((int32_t)13)
#define Synthesizer_kOnePtOh	  ((int32_t)0x2000)
#define Synthesizer_kNoiseGain	  ((int32_t)3800)
// parallel frication/burst bank gain
#define Synthesizer_kFricationGain     2.8f
#define Synthesizer_kDefaultSampleRate ((int32_t)24000)
#define Synthesizer_kFrameMs	       ((int32_t)5)
// noise power per Hz of bandwidth, so loudness holds at any rate
#define Synthesizer_kNoisePowerPerHz 4.5351474e-05f
// pre-emphasis zero corner, and the frequency its differentiator passes at unity gain
#define Synthesizer_kPreemphCornerHz   106.892522
#define Synthesizer_kPreemphUnityHz    3509.366495
#define Synthesizer_kTiltCornerScaleHz 3819.718634f
// Continuous accepted range; all rate compensation is analytic.
// Capped at 48k: frame-boundary interpolation residuals grow with
// SampFrameLen and become audible clicks above this.
#define Synthesizer_kMinSampleRate ((int32_t)8000)
#define Synthesizer_kMaxSampleRate ((int32_t)48000)

typedef struct Synthesizer_BreathBand {
	float b0, b2, a1, a2, z1, z2, gain;
} Synthesizer_BreathBand;

typedef struct SynthesizerState {
	int32_t SampFrameLen;

	int16_t VoiceChorus;
	int16_t Jitter;
	int16_t Shimmer;
	int16_t Diplophonia;
	int16_t FryAmount;
	int16_t SubglottalAmt;
	int16_t BreathAmt;
	int16_t PitchOffsetHz;

	int16_t IdentityProfile;

	int16_t LarynxOffset;
	int16_t PharyngealAmt;
	int16_t LipRounding;

	int16_t OQStressLink;
	int16_t OQF0Link;
	float	BasePitchHz;

	int32_t _sampleRate;
	int32_t _internalRate;

	//  IIR coefficients: Q15 (float * 32768)
	// Variable formants (F1-F3, NZ): interpolated per-sample inside SynthesizeFrame.
	// Fixed formants (F4, F5c, parallel bank, NP, SG): set at SetVoice time.
	// F1 cascade: tracked in (r, cos) float space  Q15 not stored.
	// F2/F3: Q15 kept for parallel bank; r/cos used for cascade interpolation.
	int32_t _f2A, _f2B, _f2C;
	int32_t _f3A, _f3B, _f3C;
	// Cascade F1-F3 physical interpolation state: pole radius and cos().
	// Interpolating in (r, cos) space guarantees B=2rcos and C=-r are always
	// consistent, so the pole z=re^(i) is always inside the unit circle for r<1.
	float _f1r, _f1cosw;
	float _f2r, _f2cosw;
	float _f3r, _f3cosw;
	// Cascade matched one-zero numerators (Vicanek 2016), interpolated per-sample
	// for F1-F3; poles stay the classic Klatt impulse-invariant pair.
	float _f1b0, _f1b1, _f2b0, _f2b1, _f3b0, _f3b1;
	// Cascade F4/F5: float matched coefficients, fixed at SetVoice.
	float _f4b0, _f4b1, _f4B, _f4C;
	float _f5cb0, _f5cb1, _f5cB, _f5cC;
	float _f6cb0, _f6cb1, _f6cB, _f6cC;
	// Cascade F7/F8: fills the >F6 envelope gap the original 10kHz Klatt
	// design got free from near-Nyquist phantom poles (Rabiner 1968 values).
	float	_f7cb0, _f7cb1, _f7cB, _f7cC;
	float	_f8cb0, _f8cb1, _f8cB, _f8cC;
	int32_t _f4pA, _f4pB, _f4pC;
	int32_t _f5pA, _f5pB, _f5pC;
	int32_t _f6pA, _f6pB, _f6pC;
	int32_t _nzA, _nzB, _nzC;
	int32_t _npA, _npB, _npC;
	int32_t _sgA, _sgB, _sgC;

	//  Cascade IIR delay taps: float (exact; avoids limit-cycle noise at high Fs)
	float _f1D1, _f1D2;
	float _f2D1, _f2D2;
	float _f3D1, _f3D2;
	float _f4D1, _f4D2;
	float _f5cD1, _f5cD2;
	float _f6cD1, _f6cD2;
	float _f7cD1, _f7cD2;
	float _f8cD1, _f8cD2;

	// LPC identity layer, reflection coefficients and gain interpolate per sample, stb_ds arrays
	float*	_lpcK;
	float*	_lpcSt;
	float*	_lpcDk;
	float	_lpcG;
	float	_pfC[2][4], _pfG[2], _pfS[2][2]; // piriform zero and pole coefficients, gains, states
	int32_t _pfRate;
	float	_lpcDg;
	int32_t _idSolveCount;
	float	_idFeat[IdentityProfiles_kNumFeatures];
	// solve grid size and LPC order follow the rate, buffers sized to match
	int32_t _idN;
	int32_t _idP;
	float*	_idTrig;
	float*	_idCorr;
	float*	_idLm;
	float*	_idHpc;
	float*	_idFixLog;
	float*	_idWork;
	int32_t _idHpcRate;
	float	_idFixKey[20];
	bool	_idFixInit;
	float	_idGainBias; // running gain the identity correction adds, nepers
	bool	_idBiasInit;
	float	_idNoiseZ[2][2];
	float	_idNoiseB[5];
	// Cascade input taps x[n-1] for the matched one-zero numerators.
	float _f1X1, _f2X1, _f3X1, _f4X1, _f5cX1, _f6cX1, _f7cX1, _f8cX1;
	float _nzD1, _nzD2;
	float _npD1, _npD2;
	float _sgD1, _sgD2;
	//  Parallel-bank IIR delay taps: Q0 (integer)
	int32_t _f2pD1, _f2pD2;
	int32_t _f3pD1, _f3pD2;
	int32_t _f4pD1, _f4pD2;
	int32_t _f5pD1, _f5pD2;
	int32_t _f6pD1, _f6pD2;
	int32_t _preemphPrev;	   // pre-emphasis one-sample delay, Q0
	int32_t _preemphA_q15;	   // pre-emphasis zero, rate-compensated at construction
	int32_t _preemphScale_q12; // grows with fs in Q12, flattens differentiator gain across rates
	float	_tiltPrev;	   // spectral tilt one-sample delay (float, matches float variant)

	Synthesizer_BreathBand _breathBank[5];
	int32_t		       _breathBankN;
	float		       _breathPrev; // pre-emphasis delay
	float		       _breathExc;  // this sample's gated breath excitation for the bank

	//  Amplitude state: Q8 (float * 256)
	int32_t _voiceAmp_q8;
	int32_t _fricAmp_q8;
	int32_t _abAmp_q8;
	int32_t _pAmp2_q8, _pAmp3_q8, _pAmp4_q8, _pAmp5_q8, _pAmp6_q8;

	//  Nasal normalisation: Q15
	int32_t _nasalNorm_q15;

	//  Glottal source (same 24-bit phase scheme as float version)
	int32_t _glotPhase;
	int32_t _glotPhaseInc;
	float	_f0PrevHz, _f0FrameHz;
	int32_t _chorusPhase;
	int32_t _chorusPhaseInc;
	// Inline polynomial parameters (replace lookup tables, eliminates staircase quantization).
	int32_t _Ne_fp; // open-phase end in 24-bit phase units
	int32_t _chorusNe_fp;
	float	_voiceGain_f; // vGain * 288.0f (matches float synth _lfGain)

	// Precomputed (1<<24)/sampleRate in Q4 for integer glotPhaseInc calculation.
	int32_t _phaseIncPerHz_q4;

	//  Source perturbation (updated at glottal cycle boundary)
	float	_shimmerScale;
	float	_diploScale;
	int32_t _cycleCount;
	int32_t _fryStallSamples;
	int32_t _diploPhase;
	// subglottal drive and fold instability, period and level deviations carry over cycle to cycle
	float _psDrive, _f0Ref, _instT, _instA, _instMul;
	// source emphasis shelf, lowpass state, high band gain and level compensation
	float _emphLp, _emphG, _emphComp;

	//  Modulation oscillator state
	// Phases in [0, 1<<17) representing [0, 2).
	uint32_t _vibratoPhase_fp;
	uint32_t _flutterPhase[3], _flutterInc[3];
	uint32_t _tremoloPhase_fp;

	// Interpolated modulation parameters.
	// VibDepth (Hz) and rates: Q8.  TremDepth, Asp, Tilt: Q15.
	int32_t _vibDepth_q8, _vibRate_q8;
	int32_t _tremDepth_q15, _tremRate_q8;
	int32_t _asp_q15;
	int32_t _tilt_q15;

	//  Pink noise state: Q15
	int32_t _pink0, _pink1, _pink2, _pink3, _pink4, _pink5, _pink6;
	// Rate-adapted poles (Q15) and gains (Q15); _pnP5mq15 is positive magnitude.
	int32_t _pnP0q15, _pnP1q15, _pnP2q15, _pnP3q15, _pnP4q15, _pnP5mq15;
	int32_t _pnG0q15, _pnG1q15, _pnG2q15, _pnG3q15, _pnG4q15, _pnG5q15;
	// White-tail gains (Q15), scaled sqrt(fs) to keep tail PSD rate-invariant.
	int32_t _pnW0q15, _pnW1q15;

	//  Noise PRNG
	int32_t _noiseSeed;

	//  OQ/tilt coupling
	float	_voiceTiltBias;
	int16_t _openQuotient;

	//  Voice configuration (set by SetVoice)
	float	_noiseAmp;
	float	_breathGain;
	int16_t _breathCycle;
	int16_t _nasalPoleFreq;
	int16_t _nasalPoleBW;
	int16_t _f4cFreq, _f4cBW;
	int16_t _f5cFreq, _f5cBW;
	int16_t _f6cFreq, _f6cBW; // fixed cascade F6 (Klatt 1980 higher-pole correction)
	int16_t _f7cFreq, _f7cBW; // fixed cascade F7 (Rabiner 1968, 6500Hz/BW720)
	int16_t _f8cFreq, _f8cBW; // fixed cascade F8 (Rabiner 1968, 7500Hz/BW1250)
	int16_t _f4pFreq, _f4pBW;
	int16_t _f5pFreq, _f5pBW;
	int16_t _f6pFreq, _f6pBW;
	int16_t _f1FreqOffset, _f2FreqOffset, _f3FreqOffset;
	int16_t _nasalFreqOffset;

	//  Output / noise scaling
	float _noiseScale;
	float _outputGain;
	float _speechVolume;
	bool  _hfEmph;
	// Precomputed integer versions used in the hot loop.
	int32_t _outputGain_q15; // _outputGain * 32768
	int32_t _noiseGain_q0;	 // (int32_t)(128.0f * _noiseAmp * _noiseScale)
} SynthesizerState;

// Sets every field for the rate (clamped to 8000-48000), identity buffers start unallocated
void Synthesizer_Init(SynthesizerState* s, int32_t sampleRate);
// Releases the identity buffers, the state needs Init before reuse
void Synthesizer_Free(SynthesizerState* s);
// Deep copy, dst must not own buffers (fresh or freed)
void Synthesizer_Copy(SynthesizerState* dst, const SynthesizerState* src);

int32_t Synthesizer_SampleRate(const SynthesizerState* s);
int16_t Synthesizer_OpenQuotient_get(const SynthesizerState* s);
void	Synthesizer_OpenQuotient_set(SynthesizerState* s, int16_t value);

void Synthesizer_SetVoice(SynthesizerState* s, int16_t nGain, bool bit16,
			  int16_t f4_Freq, int16_t f4_BW,
			  int16_t f5_Freq, int16_t f5_BW,
			  int16_t f4p_Freq, int16_t bw4p_BW,
			  int16_t f5p_Freq, int16_t bw5p_BW,
			  int16_t f6p_Freq, int16_t bw6p_BW,
			  int16_t nasal_Base, int16_t nasal_BW,
			  int16_t aGain, int16_t aCycle);

void Synthesizer_ComputeGlotWave(SynthesizerState* s, int16_t vGain);

void Synthesizer_SynthesizeFrame(SynthesizerState* s, Frame frame, int16_t* outputBuffer, int32_t offset);

void Synthesizer_Calc_Pole_Coefficients(const SynthesizerState* s, float* Acoeff, float* Bcoeff, float* Ccoeff,
					int16_t pitch, int16_t bandWidth, int32_t voiceMinBW);

void Synthesizer_Calc_Zero_Coefficients(const SynthesizerState* s, float* Acoeff, float* Bcoeff, float* Ccoeff,
					int16_t pitch, int16_t bandWidth);

void Synthesizer_Calc_Matched_Pole_Coefficients(const SynthesizerState* s, float* b0, float* b1,
						float* Bcoeff, float* Ccoeff,
						int16_t pitch, int16_t bandWidth, int32_t voiceMinBW);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_SYNTHESIZER_H
