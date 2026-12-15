#include "../include/Synthesizer.h"
#include "../include/SynthData.h"
#include "../include/VoiceData.h"

#include <cstdint>
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <map>

namespace SharpVox {

	namespace {
		constexpr int kProfS = IdentityProfiles::kSolveBins;
		constexpr int kProfN = IdentityProfiles::kNumBins;
		constexpr int kStep  = IdentityProfiles::kSolveStep;

		struct LpcSection {
			float b0, b1, b2, a1, a2;
		};

		float SectionLogMag(const LpcSection& z, float c1, float s1, float c2, float s2) {
			float nr = z.b0 + z.b1 * c1 + z.b2 * c2, ni = -z.b1 * s1 - z.b2 * s2;
			float dr = 1.0f + z.a1 * c1 + z.a2 * c2, di = -z.a1 * s1 - z.a2 * s2;
			return 0.5f * logf((nr * nr + ni * ni + 1e-30f) / (dr * dr + di * di + 1e-30f));
		}

		// All-pole fit of cascade response times correction, via power spectrum autocorrelation and Levinson.
		// Fixed sections arrive as precomputed log magnitudes, added after the moving ones.
		// trig holds rows of cos w, sin w, cos 2w, sin 2w over n bins (w 0 to pi), fixLog nf rows of n, work 3 * (p + 1)
		void SolveIdentityLpc(const LpcSection* sec, int ns, const float* fixLog, int nf, const float* corrDb, const float* trig,
				      int n, int p, float* lm, float* work, float* kOut, float& gOut, float& gainLog) {
			const float *c1 = trig, *s1 = trig + n, *c2 = trig + 2 * n, *s2 = trig + 3 * n;
			float	     mx = -1e9f;
			for(int j = 0; j < n; ++j) {
				float L = 0.0f;
				for(int q = 0; q < ns; ++q) L += SectionLogMag(sec[q], c1[j], s1[j], c2[j], s2[j]);
				for(int q = 0; q < nf; ++q) L += fixLog[q * n + j];
				lm[j] = L + corrDb[j] * 0.115129255f;
				mx    = std::max(mx, lm[j]);
			}
			// power the correction adds over the uncorrected response, in nepers of amplitude
			float ec = 0.0f, eu = 0.0f;
			for(int j = 0; j < n; ++j) {
				ec += expf(2.0f * (lm[j] - mx));
				eu += expf(2.0f * (lm[j] - corrDb[j] * 0.115129255f - mx));
			}
			gainLog = 0.5f * logf(ec / std::max(eu, 1e-30f));
			// floor at -80 dB keeps the fit away from deep notches, levels taken relative to the peak
			float *r = work, *a = work + p + 1, *tmp = work + 2 * (p + 1);
			std::fill(work, work + 3 * (p + 1), 0.0f);
			for(int j = 0; j < n; ++j) {
				float pw = expf(2.0f * (std::max(lm[j], mx - 9.2f) - mx)) * ((j == 0 || j == n - 1) ? 0.5f : 1.0f);
				float c = c1[j], cPrev = 1.0f, cCur = c;
				r[0] += pw;
				r[1] += pw * c;
				for(int k = 2; k <= p; ++k) {
					float cNext = 2.0f * c * cCur - cPrev;
					r[k] += pw * cNext;
					cPrev = cCur;
					cCur  = cNext;
				}
			}
			// 1e-5 noise floor keeps the float recursion stable
			r[0] *= 1.0f + 1e-5f;
			a[0]	= 1.0f;
			float e = r[0];
			for(int i = 1; i <= p; ++i) {
				float acc = r[i];
				for(int j = 1; j < i; ++j) acc += a[j] * r[i - j];
				float k = -acc / e;
				if(fabsf(k) >= 0.9995f) break;
				for(int j = 1; j < i; ++j) tmp[j] = a[j] + k * a[i - j];
				for(int j = 1; j < i; ++j) a[j] = tmp[j];
				a[i]	= k;
				kOut[i] = k;
				e *= 1.0f - k * k;
			}
			gOut = expf(mx) * sqrtf(std::max(e / (n - 1), 1e-30f));
		}
	}

	// Sin LUT: 512 entries, Q1
	// Phase [0, 1<<17) maps to [0, 2); index = phase >> 8.

	static int16_t s_sin_lut[512];
	static bool    s_sin_lut_ready = false;

	void Synthesizer::InitSinLut() {
		if(s_sin_lut_ready) return;
		for(int i = 0; i < 512; i++) {
			s_sin_lut[i] = (int16_t)(32767.0f * sinf(2.0f * (float)M_PI * i / 512.0f));
		}
		s_sin_lut_ready = true;
	}

	static inline int32_t fp_sin(uint32_t phase) {
		return s_sin_lut[(phase >> 8) & 511];
	}

	//  Q15 coefficient helper

	void Synthesizer::ToQ15(float A, float B, float C,
				       int32_t& Aq, int32_t& Bq, int32_t& Cq) {
		Aq = (int32_t)(A * 32768.0f);
		Bq = (int32_t)(B * 32768.0f);
		Cq = (int32_t)(C * 32768.0f);
	}

	//  IIR step: Q15 coefficients x Q0 delay taps
	// Equivalent to float: out = A*x + B*d1 + C*d2.
	// Products Q15*Q0 = Q15; shift right 15 gives Q0 result.

	static inline int32_t fp_iir(int32_t A, int32_t B, int32_t C,
				     int32_t x, int32_t& d1, int32_t& d2) {
		int64_t acc = (int64_t)A * x + (int64_t)B * d1 + (int64_t)C * d2;
		int32_t y   = (int32_t)(acc >> 15);
		d2	    = d1;
		d1	    = y;
		return y;
	}

	// Cascade IIR with float delay taps  avoids integer quantization artifacts
	// at high sample rates where pole radii approach 1.  Q15 coefficients are
	// converted to float inline; the cost is negligible vs. the synthesis loop.
	static inline float fp_iir_f(int32_t A, int32_t B, int32_t C,
				     float x, float& d1, float& d2) {
		static const float k = 1.0f / 32768.0f;
		float		   y = A * k * x + B * k * d1 + C * k * d2;
		d2		     = d1;
		d1		     = y;
		return y;
	}

	// Matched one-zero resonator step (Vicanek 2016): numerator b0 + b1*z^-1
	// over the classic Klatt pole pair. x1 holds the previous input sample.
	static inline float fp_iir_zff(float b0, float b1, float B, float C,
				       float x, float& x1, float& d1, float& d2) {
		float y = b0 * x + b1 * x1 + B * d1 + C * d2;
		x1	= x;
		d2	= d1;
		d1	= y;
		return y;
	}

	// KLGLOTT88 flow tau^2*(1-tau) blended with the legacy pulse; kGlotTilt sets
	// brightness (0 = full bass/-6 dB/oct, higher lifts 1-3 kHz presence).
	static constexpr float kGlotTilt = 0.10f;
	static inline float    GlotPulse(float tau) {
		return (1.0f - kGlotTilt) * (tau * tau * (1.0f - tau)) + kGlotTilt * (tau * (0.33333333f - tau * 0.5f));
	}

	// polyBLEP band-limited value-step correction (t = phase distance in [0,1), dt = f0/fs).
	// Scale by step/2 at the call site.
	static inline float PolyBlep(float t, float dt) {
		if(t < dt) {
			float q = t / dt;
			return 2.0f * q - q * q - 1.0f;
		}
		if(t > 1.0f - dt) {
			float q = (t - 1.0f) / dt;
			return q * q + 2.0f * q + 1.0f;
		}
		return 0.0f;
	}

	// integral of polyBLEP, for slope kinks
	static inline float PolyBlamp(float t, float dt) {
		if(t < dt) {
			float q = t / dt;
			float o = 1.0f - q;
			return (dt / 3.0f) * o * o * o;
		}
		if(t > 1.0f - dt) {
			float q = (t - 1.0f) / dt;
			float o = 1.0f + q;
			return (dt / 3.0f) * o * o * o;
		}
		return 0.0f;
	}

	// KLGLOTT pulse + polyBLEP/polyBLAMP corrections for its closure step and slope kinks
	// kills low sample rate foldback
	static inline float GlotPulseBL(int32_t phi, int32_t ne, int32_t phaseInc) {
		float s = 0.0f;
		if(phi < ne) {
			s = GlotPulse((float)phi / (float)ne);
		}
		float dt = (float)phaseInc * (1.0f / 16777216.0f);
		if(dt > 0.0f && dt < 1.0f) {
			float tCl   = (float)((phi - ne) & 0xFFFFFF) * (1.0f / 16777216.0f);
			float tOn   = (float)(phi & 0xFFFFFF) * (1.0f / 16777216.0f);
			float invOq = 16777216.0f / (float)ne;
			s += (1.0f / 120.0f) * PolyBlep(tCl, dt) + 0.9667f * invOq * PolyBlamp(tCl, dt) - 0.0333f * invOq * PolyBlamp(tOn, dt);
		}
		return s;
	}

	//  Constructor

	Synthesizer::Synthesizer(int32_t sampleRate) {
		if(sampleRate < KMinSampleRate || sampleRate > KMaxSampleRate) {
			sampleRate = sampleRate < KMinSampleRate ? KMinSampleRate : KMaxSampleRate;
		}

		InitSinLut();

		_sampleRate   = sampleRate;
		_internalRate = sampleRate;
		// White noise PSD in-band falls as 1/fs, so amplitude must rise as
		// sqrt(fs) to keep noise loudness rate-invariant through fixed-Hz filters.
		_noiseScale = sqrtf((float)sampleRate * kNoisePowerPerHz);
		_outputGain   = 4.10f;
		_speechVolume = 150.0f;
		_hfEmph	      = true;

		_outputGain_q15 = (int32_t)(_outputGain * 32768.0f);
		_noiseGain_q0	= 0; // set in SetVoice

		// Pre-emphasis zero, rate-compensated so its corner stays at ~107 Hz.
		// A fixed 0.97 puts the zero at a fixed fraction of Nyquist, which costs
		// ~1.5 dB of 2-4 kHz energy per doubling of rate.
		_preemphA_q15 = (int32_t)(std::exp(-2.0 * M_PI * kPreemphCornerHz / sampleRate) * 32768.0 + 0.5);

		// The differentiator's passband gain falls as 1/fs with the corner fixed
		// in Hz, normalising to unity gain at a fixed frequency makes the output level rate-invariant.
		_preemphScale_q12 = (int32_t)(4096.0 * sampleRate / (2.0 * M_PI * kPreemphUnityHz) + 0.5);

		// (1<<28)/sampleRate in Q4: glotPhaseInc = effF0Hz * _phaseIncPerHz_q4 >> 4
		_phaseIncPerHz_q4 = (int32_t)((1LL << 28) / sampleRate);

		double	rawLen = sampleRate * KFrameMs / 1000.0;
		int32_t len    = (int32_t)std::floor(rawLen + 0.5);
		if(len < 2) len = 2;
		SampFrameLen = len;

		// Fixed subglottal resonator ~350 Hz / BW 80.
		{
			float A, B, C;
			Calc_Pole_Coefficients(A, B, C, HzToPitch(350), 80);
			ToQ15(A, B, C, _sgA, _sgB, _sgC);
		}

		// Zero-initialise IIR coefficients.
		_f2A = _f2B = _f2C = 0;
		_f3A = _f3B = _f3C = 0;
		_f4b0 = _f4b1 = _f4B = _f4C = 0.0f;
		_f5cb0 = _f5cb1 = _f5cB = _f5cC = 0.0f;
		_f6cb0 = _f6cb1 = _f6cB = _f6cC = 0.0f;
		_f7cb0 = _f7cb1 = _f7cB = _f7cC = 0.0f;
		_f8cb0 = _f8cb1 = _f8cB = _f8cC = 0.0f;
		_f4pA = _f4pB = _f4pC = 0;
		_f5pA = _f5pB = _f5pC = 0;
		_f6pA = _f6pB = _f6pC = 0;
		_nzA = _nzB = _nzC = 0;
		_npA = _npB = _npC = 0;

		// Cascade F1-F3 physical interpolation state: neutral (pole at origin, unity numerator).
		_f1r	= 0.0f;
		_f1cosw = 1.0f;
		_f2r	= 0.0f;
		_f2cosw = 1.0f;
		_f3r	= 0.0f;
		_f3cosw = 1.0f;
		_f1b0	= 1.0f;
		_f1b1	= 0.0f;
		_f2b0	= 1.0f;
		_f2b1	= 0.0f;
		_f3b0	= 1.0f;
		_f3b1	= 0.0f;

		// Zero-initialise delay taps and filter state.
		_f1D1 = _f1D2 = 0;
		_f2D1 = _f2D2 = 0;
		_f3D1 = _f3D2 = 0;
		_f4D1 = _f4D2 = 0;
		_f5cD1 = _f5cD2 = 0;
		_f6cD1 = _f6cD2 = 0;
		_f7cD1 = _f7cD2 = 0;
		_f8cD1 = _f8cD2 = 0;
		_f1X1 = _f2X1 = _f3X1 = _f4X1 = _f5cX1 = _f6cX1 = _f7cX1 = _f8cX1 = 0.0f;
		_f2pD1 = _f2pD2 = 0;
		_f3pD1 = _f3pD2 = 0;
		_f4pD1 = _f4pD2 = 0;
		_f5pD1 = _f5pD2 = 0;
		_f6pD1 = _f6pD2 = 0;
		_nzD1 = _nzD2 = 0;
		_npD1 = _npD2 = 0;
		_sgD1 = _sgD2 = 0;
		_preemphPrev  = 0;
		_tiltPrev     = 0;
		_breathPrev   = 0.0f;
		_breathExc    = 0.0f;
		_breathBankN  = 0;
		for(auto& b : _breathBank) b = BreathBand{0, 0, 0, 0, 0, 0, 0};

		_voiceAmp_q8 = _fricAmp_q8 = _abAmp_q8 = 0;
		_pAmp2_q8 = _pAmp3_q8 = _pAmp4_q8 = _pAmp5_q8 = _pAmp6_q8 = 0;
		_nasalNorm_q15						  = 32768;

		_glotPhase = _glotPhaseInc = 0;
		_chorusPhase = _chorusPhaseInc = 0;
		_Ne_fp = _chorusNe_fp = 655360;
		_voiceGain_f	      = 0.0f;
#ifdef SHARPVOX_SAMPLED_GLOT
		_useSampledGlot = false;
		_sgNatPitchHz	= 1.0f;
		_sgPhase	= 0.0f;
		_sgBufSize	= 0;
#endif

		_shimmerScale	 = 1.0f;
		_diploScale	 = 1.0f;
		_cycleCount	 = 0;
		_fryStallSamples = 0;
		_diploPhase	 = 0;
		_psDrive = 1.0f, _f0Ref = 0.0f, _instT = 0.0f, _instA = 0.0f, _instMul = 1.0f;
		_emphLp = 0.0f, _emphG = 1.0f, _emphComp = 1.0f;

		_vibratoPhase_fp = 0;
		_tremoloPhase_fp = 0;
		_vibDepth_q8	 = 0;
		_vibRate_q8	 = 0;
		_tremDepth_q15	 = 0;
		_tremRate_q8	 = 0;
		_asp_q15	 = 0;
		_tilt_q15	 = 0;

		_pink0 = _pink1 = _pink2 = _pink3 = _pink4 = _pink5 = _pink6 = 0;

		{
			// pink filter poles (Hz) and gains, the gain is scaled by sqrt(1-p^2) to hold each band's power
			const float fc[] = {4.0030f, 23.5212f, 110.5123f, 502.8682f, 2098.0291f, 955.7191f};
			const float gc[] = {1.1630260f, 0.6506146f, 0.6227295f, 0.6219949f, 0.6381403f, 0.0260753f};
			int32_t*    pq[] = {&_pnP0q15, &_pnP1q15, &_pnP2q15, &_pnP3q15, &_pnP4q15, &_pnP5mq15};
			int32_t*    gq[] = {&_pnG0q15, &_pnG1q15, &_pnG2q15, &_pnG3q15, &_pnG4q15, &_pnG5q15};
			for(int i = 0; i < 6; i++) {
				float p = expf(-2.0f * (float)M_PI * fc[i] / (float)sampleRate);
				float g = gc[i] * sqrtf(1.0f - p * p);
				*pq[i]	= (int32_t)(p * 32768.0f);
				*gq[i]	= (int32_t)(g * 32768.0f);
			}
			// The two white passthrough terms need the same PSD compensation the
			// poles get above, gain sqrt(fs) keeps the flat tail level fixed.
			float ws = sqrtf((float)sampleRate);
			_pnW0q15 = (int32_t)(118.349472f * ws);
			_pnW1q15 = (int32_t)(25.583797f * ws);
		}

		_noiseSeed = 0x12345;

		_noiseAmp      = 0.0f;
		_breathGain    = 0.0f;
		_breathCycle   = 0;
		_nasalPoleFreq = 0;
		_nasalPoleBW   = 0;
		_f4cFreq = _f4cBW = 0;
		_f5cFreq = _f5cBW = 0;
		_f4pFreq = _f4pBW = 0;
		_f5pFreq = _f5pBW = 0;
		_f6pFreq = _f6pBW = 0;

		_voiceTiltBias = 0.0f;
		_openQuotient  = 50;
	}

	//  SetVoice

	void Synthesizer::SetVoice(int16_t nGain, bool bit16,
					  int16_t f4_Freq, int16_t f4_BW,
					  int16_t f5_Freq, int16_t f5_BW,
					  int16_t f4p_Freq, int16_t bw4p_BW,
					  int16_t f5p_Freq, int16_t bw5p_BW,
					  int16_t f6p_Freq, int16_t bw6p_BW,
					  int16_t nasal_Base, int16_t nasal_BW,
					  int16_t aGain, int16_t aCycle) {
		_breathGain  = (aGain * KNoiseGain) / 100.0f;
		_breathCycle = aCycle;

		_noiseAmp = nGain / 100.0f;
		if(bit16) _noiseAmp *= (0xCCCC / 65536.0f);

		_f4cFreq = HzToPitch(f4_Freq);
		_f4cBW	 = f4_BW;
		_f5cFreq = HzToPitch(f5_Freq);
		_f5cBW	 = f5_BW;
		// Fixed cascade F6: Klatt 1980 higher-pole correction (4900Hz, BW 1000, NFC=6).
		_f6cFreq = HzToPitch(4900);
		_f6cBW	 = 1000;
		// Fixed cascade F7/F8: Rabiner 1968 high poles the classic 10kHz Klatt got
		// free from phantom near-Nyquist poles, absent at 48kHz. Refills the >F6
		// voiced envelope so vowels do not cliff above 5kHz. Nyquist-clamped below.
		_f7cFreq       = HzToPitch(6500);
		_f7cBW	       = 720;
		_f8cFreq       = HzToPitch(7500);
		_f8cBW	       = 1250;
		_f4pFreq       = HzToPitch(f4p_Freq);
		_f4pBW	       = bw4p_BW;
		_f5pFreq       = HzToPitch(f5p_Freq);
		_f5pBW	       = bw5p_BW;
		_f6pFreq       = HzToPitch(f6p_Freq);
		_f6pBW	       = bw6p_BW;
		_nasalPoleFreq = HzToPitch(nasal_Base);
		_nasalPoleBW   = nasal_BW;

		// No _noiseScale here: the pink generator's pole and tail gains already
		// hold its PSD rate-invariant, so scaling again overshot at high rates.
		_noiseGain_q0 = (int32_t)(128.0f * _noiseAmp * KFricationGain);

		InitFixedFormants();
	}

	// White-noise RMS gain of the DC-normalized two-pole resonator, applying
	// the same near-Nyquist clamp as Calc_Pole_Coefficients. Ratio against the
	// analog limit hz*sqrt(pi/bw) holds a branch's loudness rate-invariant.
	static float ResonatorNoiseGain(float hz, float bw, float fs) {
		float nyq = fs * 0.5f;
		if(hz >= nyq * 0.85f) {
			hz = nyq * 0.80f;
			bw = std::max(bw, 2000.0f);
		}
		float r	 = expf(-(float)M_PI * bw / fs);
		float w0 = 2.0f * (float)M_PI * hz / fs;
		float B = 2.0f * r * cosf(w0), C = -r * r, A = 1.0f - B - C;
		// Closed form for sum h[n]^2 of 1/(1 - B/z - C/z^2), times fs to turn
		// the normalized-frequency integral into Hz (input PSD is flat in Hz).
		return A * sqrtf(fs * (1.0f - C) / ((1.0f + C) * ((1.0f - C) * (1.0f - C) - B * B)));
	}

	void Synthesizer::InitFixedFormants() {
		float A, B, C;

		Calc_Matched_Pole_Coefficients(_f4b0, _f4b1, _f4B, _f4C, _f4cFreq, _f4cBW);
		Calc_Matched_Pole_Coefficients(_f5cb0, _f5cb1, _f5cB, _f5cC, _f5cFreq, _f5cBW);
		Calc_Matched_Pole_Coefficients(_f6cb0, _f6cb1, _f6cB, _f6cC, _f6cFreq, _f6cBW);
		Calc_Matched_Pole_Coefficients(_f7cb0, _f7cb1, _f7cB, _f7cC, _f7cFreq, _f7cBW);
		Calc_Matched_Pole_Coefficients(_f8cb0, _f8cb1, _f8cB, _f8cC, _f8cFreq, _f8cBW);

		// No amplitude fade near Nyquist: Calc_Pole_Coefficients clamps such
		// poles to 0.8*nyq with widened BW (S was fully silent at 8 kHz), and
		// peak normalization keeps each branch's loudness rate-invariant.
		auto noiseComp = [&](int16_t pitchCode, int16_t bwv, float levelDb) -> float {
			float hz = (float)PitchToHz(pitchCode);
			return powf(10.0f, levelDb / 20.0f) * hz * sqrtf((float)M_PI / (float)bwv) / ResonatorNoiseGain(hz, (float)bwv, (float)_internalRate);
		};

		Calc_Pole_Coefficients(A, B, C, _f4pFreq, _f4pBW);
		A *= (KNoiseGain / 8192.0f) * noiseComp(_f4pFreq, _f4pBW, 0.70f);
		ToQ15(A, B, C, _f4pA, _f4pB, _f4pC);

		Calc_Pole_Coefficients(A, B, C, _f5pFreq, _f5pBW);
		A *= (KNoiseGain / 8192.0f) * noiseComp(_f5pFreq, _f5pBW, 0.95f);
		ToQ15(A, B, C, _f5pA, _f5pB, _f5pC);

		Calc_Pole_Coefficients(A, B, C, _f6pFreq, _f6pBW);
		A *= (KNoiseGain / 8192.0f) * noiseComp(_f6pFreq, _f6pBW, 2.85f);
		ToQ15(A, B, C, _f6pA, _f6pB, _f6pC);

		Calc_Pole_Coefficients(A, B, C, _nasalPoleFreq, _nasalPoleBW);
		ToQ15(A, B, C, _npA, _npB, _npC);
	}

	void Synthesizer::ComputeGlotWave(int16_t vGain) {
		float Oq       = 0.30f + _openQuotient * 0.004f;
		float chorusOq = Oq + VoiceChorus * 0.0004f;

		_Ne_fp	     = std::max((int32_t)655360, std::min((int32_t)16056320, (int32_t)roundf(Oq * 16777216.0f)));
		_chorusNe_fp = std::max((int32_t)655360, std::min((int32_t)16056320, (int32_t)roundf(chorusOq * 16777216.0f)));
		_voiceGain_f = (vGain > 0) ? (vGain * 1140.0f) : 0.0f;
	}

#ifdef SHARPVOX_SAMPLED_GLOT

	void Synthesizer::SetGlottalSample(const float* pcm, int32_t length,
						  int32_t srcRate, float naturalPitchHz) {
		float	ratio  = (float)_sampleRate / (float)srcRate;
		int32_t outLen = std::max((int32_t)2, (int32_t)roundf((float)length * ratio));
		_sgBuf.resize(outLen);
		float invRatio = 1.0f / ratio;
		for(int32_t i = 0; i < outLen; i++) {
			float	srcPos = (float)i * invRatio;
			int32_t s0     = (int32_t)srcPos;
			int32_t s1     = std::min(s0 + 1, length - 1);
			float	frac   = srcPos - (float)s0;
			_sgBuf[i]      = pcm[s0] + frac * (pcm[s1] - pcm[s0]);
		}
		float maxAbs = 0.0f;
		for(float v : _sgBuf) {
			float a = v < 0 ? -v : v;
			if(a > maxAbs) maxAbs = a;
		}
		if(maxAbs > 0.0f) {
			float inv = 0.5f / maxAbs;
			for(float& v : _sgBuf) v *= inv;
		}
		_sgNatPitchHz	= (naturalPitchHz > 0.0f) ? naturalPitchHz : 1.0f;
		_sgBufSize	= outLen;
		_sgPhase	= 0.0f;
		_useSampledGlot = true;
	}

	void Synthesizer::ClearGlottalSample() {
		_useSampledGlot = false;
		_sgBuf.clear();
		_sgBuf.shrink_to_fit();
		_sgBufSize = 0;
		_sgPhase   = 0.0f;
	}

#endif // SHARPVOX_SAMPLED_GLOT

	//  AdjFormant / NextNoise

	int16_t Synthesizer::AdjFormant(int16_t pitch, int32_t formant) {
		if(LarynxOffset == 0 && PharyngealAmt == 0 && LipRounding == 0) return pitch;
		int32_t hz = PitchToHz(pitch) + LarynxOffset;
		hz += formant == 1   ? PharyngealAmt - (LipRounding / 2)
		      : formant == 2 ? -PharyngealAmt * 2 - (LipRounding * 3)
		      : formant == 3 ? -LipRounding
				     : 0;
		hz = std::max(hz, (int32_t)50);
		hz = std::min(hz, (int32_t)8000);
		return HzToPitch((int16_t)hz);
	}

	int32_t Synthesizer::NextNoise() {
		_noiseSeed = (_noiseSeed * 1103515245 + 12345) & 0x7FFFFFFF;
		return (_noiseSeed >> 16) & 0xFF;
	}

	//  Pink noise (Q15)
	// State variables are Q15.  White input (NextNoise()-128)<<8  32768 (Q15).
	// Poles and gains are rate-adapted at construction; _pnP*q15/_pnG*q15 are Q15.

	int32_t Synthesizer::NextPinkNoise_q15() {
		int32_t w = (NextNoise() - 128) << 8; // Q15 white noise

		_pink0	    = (int32_t)(((int64_t)_pnP0q15 * _pink0 + (int64_t)_pnG0q15 * w) >> 15);
		_pink1	    = (int32_t)(((int64_t)_pnP1q15 * _pink1 + (int64_t)_pnG1q15 * w) >> 15);
		_pink2	    = (int32_t)(((int64_t)_pnP2q15 * _pink2 + (int64_t)_pnG2q15 * w) >> 15);
		_pink3	    = (int32_t)(((int64_t)_pnP3q15 * _pink3 + (int64_t)_pnG3q15 * w) >> 15);
		_pink4	    = (int32_t)(((int64_t)_pnP4q15 * _pink4 + (int64_t)_pnG4q15 * w) >> 15);
		_pink5	    = (int32_t)((-(int64_t)_pnP5mq15 * _pink5 - (int64_t)_pnG5q15 * w) >> 15);
		int32_t sum = _pink0 + _pink1 + _pink2 + _pink3 + _pink4 + _pink5 + _pink6 + (int32_t)(((int64_t)_pnW0q15 * w) >> 15);
		_pink6	    = (int32_t)(((int64_t)_pnW1q15 * w) >> 15);

		return (int32_t)(((int64_t)5898 * sum) >> 15);
	}

	//  Calc_Pole / Calc_Zero Coefficients
	// Identical to float version  output is float A/B/C, converted to Q15 by callers.

	void Synthesizer::Calc_Pole_Coefficients(float& Acoeff, float& Bcoeff, float& Ccoeff,
							int16_t pitch, int16_t bandWidth,
							int32_t voiceMinBW) {
		if(bandWidth > KMaxBandWidth) bandWidth = (int16_t)KMaxBandWidth;
		if(bandWidth < voiceMinBW) bandWidth = (int16_t)voiceMinBW;
		if(pitch < 256) pitch = 256;

		float hz      = (float)PitchToHz(pitch);
		float nyquist = _internalRate * 0.5f;
		if(hz >= nyquist * 0.85f) {
			hz	  = nyquist * 0.80f;
			bandWidth = std::max(bandWidth, (int16_t)2000);
		}
		float r = expf(-(float)M_PI * bandWidth / _internalRate);
		float w = 2.0f * (float)M_PI * hz / _internalRate;
		Ccoeff	= -(r * r);
		Bcoeff	= 2.0f * r * cosf(w);
		Acoeff	= 1.0f - Bcoeff - Ccoeff;
	}

	// Matched one-zero resonator (Vicanek 2016, "Matched Second Order Digital
	// Filters", sec 4.1): same impulse-invariant poles as Calc_Pole_Coefficients,
	// but numerator b0+b1*z^-1 fitted so |H| matches the analog resonance
	// prototype H(s)=w0^2/(w0^2+s*w0/Q+s^2) with f0=sqrt(F^2+(BW/2)^2), Q=f0/BW.
	void Synthesizer::Calc_Matched_Pole_Coefficients(float& b0, float& b1,
								float& Bcoeff, float& Ccoeff,
								int16_t pitch, int16_t bandWidth,
								int32_t voiceMinBW) {
		if(bandWidth > KMaxBandWidth) bandWidth = (int16_t)KMaxBandWidth;
		if(bandWidth < voiceMinBW) bandWidth = (int16_t)voiceMinBW;
		if(pitch < 256) pitch = 256;

		double hz      = (double)PitchToHz(pitch);
		double nyquist = _internalRate * 0.5;
		if(hz >= nyquist * 0.85) {
			hz	  = nyquist * 0.80;
			bandWidth = std::max(bandWidth, (int16_t)2000);
		}
		double bw = bandWidth, fs = _internalRate;
		// Poles: identical values to Calc_Pole_Coefficients (Klatt sign convention).
		double a1 = -2.0 * std::exp(-M_PI * bw / fs) * std::cos(2.0 * M_PI * hz / fs);
		double a2 = std::exp(-2.0 * M_PI * bw / fs);
		Bcoeff	  = (float)(-a1);
		Ccoeff	  = (float)(-a2);

		double f0 = std::sqrt(hz * hz + 0.25 * bw * bw);
		double Q  = f0 / bw;
		double w0 = 2.0 * M_PI * f0 / fs;
		// Vicanek eq. 26-27, 31-34. Double precision required for the B1 cancellation.
		double p1 = std::sin(0.5 * w0);
		p1 *= p1;
		double p0 = 1.0 - p1;
		double A0 = 1.0 + a1 + a2;
		A0 *= A0;
		double A1 = 1.0 - a1 + a2;
		A1 *= A1;
		double A2  = -4.0 * a2;
		double R1  = (A0 * p0 + A1 * p1 + A2 * 4.0 * p0 * p1) * Q * Q;
		double B1  = (R1 - A0 * p0) / p1;
		double sB0 = 1.0 + a1 + a2;
		if(B1 <= 0.0) {
			// Degenerate fit: fall back to the all-pole unity-DC numerator.
			b0 = (float)sB0;
			b1 = 0.0f;
			return;
		}
		b0 = (float)(0.5 * (sB0 + std::sqrt(B1)));
		b1 = (float)(sB0 - b0);
	}

	void Synthesizer::Calc_Zero_Coefficients(float& Acoeff, float& Bcoeff, float& Ccoeff,
							int16_t pitch, int16_t bandWidth) {
		if(bandWidth > KMaxBandWidth) bandWidth = (int16_t)KMaxBandWidth;
		if(pitch < 256) pitch = 256;

		float hz = (float)PitchToHz(pitch);
		float r	 = expf(-(float)M_PI * bandWidth / _internalRate);
		float w	 = 2.0f * (float)M_PI * hz / _internalRate;
		Ccoeff	 = r * r;
		Bcoeff	 = -2.0f * r * cosf(w);
		Acoeff	 = 1.0f + Bcoeff + Ccoeff;
	}

	//  SynthesizeFrame

	void Synthesizer::SynthesizeFrame(Frame frame, int16_t* outputBuffer, int32_t offset) {

		//  Frame-boundary target amplitudes (Q8 = float * 256)
		// Level rises 8.7 dB per doubling of pressure above phonation threshold (Titze and Sundberg 1992).
		// Threshold is 0.2 kPa at speaking pitch against 0.96 kPa phrase-initial lung pressure.
		_psDrive	  = frame.Drive / 100.0f;
		float excess	  = std::max(0.0f, (_psDrive - 0.208f) / 0.792f);
		float levelExcess = excess;
		// Effort scales pressure above threshold, 50 conversational and 0 unset. Loud adds 10 dB,
		// soft takes 4.5 dB off (Holmberg et al. 1988, Traunmuller and Eriksson 2000). Listeners judge
		// effort by spectrum and F0 more than level, so output level takes a third of it for headroom.
		if(frame.Effort != 0) {
			float e = frame.Effort / 50.0f - 1.0f;
			float m	 = exp2f((e > 0.0f ? 7.6f : 3.6f) * e / 8.7f);
			excess *= m;
			levelExcess *= powf(m, 0.35f);
			_psDrive = 0.208f + 0.792f * excess;
		}
		// Faster closure at higher pressure lifts partials above 2 F0 against the fundamental. Shelf gain is 3x
		// the target since a third of it reaches the 1-5 kHz balance, 0.33 dB per dB of level, 0.44 for high
		// voices (Sundberg and Nordenberg 2006). Level is compensated so the shelf only redistributes energy.
		float emphK	  = 1.0f + 0.33f * std::max(0.0f, std::min(1.0f, (BasePitchHz - 110.0f) / 110.0f));
		float emphDb	  = std::max(-12.0f, std::min(12.0f, emphK * 29.0f * log10f(std::max(excess, 0.01f))));
		float dEmphG	  = (powf(10.0f, emphDb / 20.0f) - _emphG) / SampFrameLen;
		float dEmphComp	  = (powf(10.0f, -0.7f * emphDb / 20.0f) - _emphComp) / SampFrameLen;
		float emphHz	  = frame.F0 > 0 ? std::max(150.0f, std::min(600.0f, 2.0f * (float)PitchToHz(frame.F0))) : 300.0f;
		float emphA	  = 1.0f - expf(-2.0f * (float)M_PI * emphHz / (float)_sampleRate);
		int32_t tVoiceAmp = (int32_t)(frame.Av * _speechVolume * 256.0f * std::pow(levelExcess, 1.45f));
		int32_t tFricAmp  = (int32_t)(frame.Af * _speechVolume * 4.0f * 256.0f);
		int32_t tAbAmp	  = (int32_t)(frame.AB * _speechVolume * 256.0f);
		int32_t tPAmp2	  = (int32_t)(frame.A2 / 32.0f * 256.0f);
		int32_t tPAmp3	  = (int32_t)(frame.A3 / 32.0f * 256.0f);
		int32_t tPAmp4	  = (int32_t)(frame.A4 / 32.0f * 256.0f);
		int32_t tPAmp5	  = (int32_t)(frame.A5 / 32.0f * 256.0f);
		int32_t tPAmp6	  = (int32_t)(frame.A6 / 32.0f * 256.0f);

		//  Onset reset (voiced/fricated start from silence)
		if(_voiceAmp_q8 == 0 && _fricAmp_q8 == 0 && (tVoiceAmp > 0 || tFricAmp > 0)) {
			_glotPhase	 = 0;
			_chorusPhase	 = 0;
			_shimmerScale	 = 1.0f;
			_diploScale	 = 1.0f;
			_cycleCount	 = 0;
			_fryStallSamples = 0;
			_diploPhase	 = 0;
#ifdef SHARPVOX_SAMPLED_GLOT
			_sgPhase = 0.0f;
#endif
			_sgD1 = _sgD2 = 0;
			_f1D1 = _f1D2 = _f2D1 = _f2D2 = _f3D1 = _f3D2 = _f4D1 = _f4D2 = _f5cD1 = _f5cD2 = _f6cD1 = _f6cD2 = 0;
			_f7cD1 = _f7cD2 = _f8cD1 = _f8cD2 = 0;
			_f1X1 = _f2X1 = _f3X1 = _f4X1 = _f5cX1 = _f6cX1 = _f7cX1 = _f8cX1 = 0.0f;
			_npD1 = _npD2 = _nzD1 = _nzD2 = 0;
			_preemphPrev		      = 0;
			_tiltPrev		      = 0;

			float A, B, C;
			Calc_Matched_Pole_Coefficients(_f1b0, _f1b1, B, C, AdjFormant((int16_t)(frame.F1 + _f1FreqOffset), 1), frame.Bw1);
			_f1r	= sqrtf(-C);
			_f1cosw = (_f1r > 0.0f) ? B / (2.0f * _f1r) : 1.0f;
			Calc_Matched_Pole_Coefficients(_f2b0, _f2b1, B, C, AdjFormant((int16_t)(frame.F2 + _f2FreqOffset), 2), frame.Bw2);
			_f2r	= sqrtf(-C);
			_f2cosw = (_f2r > 0.0f) ? B / (2.0f * _f2r) : 1.0f;
			_f2B	= (int32_t)(2.0f * _f2r * _f2cosw * 32768.0f);
			_f2C	= -(int32_t)(_f2r * _f2r * 32768.0f);
			_f2A	= 32768 - _f2B - _f2C;
			Calc_Matched_Pole_Coefficients(_f3b0, _f3b1, B, C, AdjFormant((int16_t)(frame.F3 + _f3FreqOffset), 3), frame.Bw3);
			_f3r	= sqrtf(-C);
			_f3cosw = (_f3r > 0.0f) ? B / (2.0f * _f3r) : 1.0f;
			_f3B	= (int32_t)(2.0f * _f3r * _f3cosw * 32768.0f);
			_f3C	= -(int32_t)(_f3r * _f3r * 32768.0f);
			_f3A	= 32768 - _f3B - _f3C;

			if(frame.FNZ != _nasalPoleFreq) {
				Calc_Zero_Coefficients(A, B, C, (int16_t)(frame.FNZ + _nasalFreqOffset), _nasalPoleBW);
				_nasalNorm_q15 = (A != 0.0f)
						     ? (int32_t)((_npA / 32768.0f) / A * 32768.0f)
						     : 32768;
				ToQ15(A, B, C, _nzA, _nzB, _nzC);
			} else {
				_nzA	       = _npA;
				_nzB	       = -_npB;
				_nzC	       = -_npC;
				_nasalNorm_q15 = 32768;
			}

			_voiceAmp_q8 = 0;
			_fricAmp_q8  = 0;
			_abAmp_q8    = 0;
			_pAmp2_q8    = tPAmp2;
			_pAmp3_q8    = tPAmp3;
			_pAmp4_q8    = tPAmp4;
			_pAmp5_q8    = tPAmp5;
			_pAmp6_q8    = tPAmp6;
		}

		//  Target (r, cos) and matched numerator for variable cascade formants
		float f1T_b0, f1T_b1, f1TB, f1TC, f2T_b0, f2T_b1, f2TB, f2TC, f3T_b0, f3T_b1, f3TB, f3TC;
		Calc_Matched_Pole_Coefficients(f1T_b0, f1T_b1, f1TB, f1TC, AdjFormant((int16_t)(frame.F1 + _f1FreqOffset), 1), frame.Bw1);
		Calc_Matched_Pole_Coefficients(f2T_b0, f2T_b1, f2TB, f2TC, AdjFormant((int16_t)(frame.F2 + _f2FreqOffset), 2), frame.Bw2);
		Calc_Matched_Pole_Coefficients(f3T_b0, f3T_b1, f3TB, f3TC, AdjFormant((int16_t)(frame.F3 + _f3FreqOffset), 3), frame.Bw3);

		float f1T_r = sqrtf(-f1TC), f1T_cw = f1T_r > 0.0f ? f1TB / (2.0f * f1T_r) : 1.0f;
		float f2T_r = sqrtf(-f2TC), f2T_cw = f2T_r > 0.0f ? f2TB / (2.0f * f2T_r) : 1.0f;
		float f3T_r = sqrtf(-f3TC), f3T_cw = f3T_r > 0.0f ? f3TB / (2.0f * f3T_r) : 1.0f;

		int32_t nzTA_q, nzTB_q, nzTC_q, tNasalNorm_q15 = 32768;
		if(frame.FNZ != _nasalPoleFreq) {
			float A, B, C;
			Calc_Zero_Coefficients(A, B, C, (int16_t)(frame.FNZ + _nasalFreqOffset), _nasalPoleBW);
			tNasalNorm_q15 = (A != 0.0f)
					     ? (int32_t)((_npA / 32768.0f) / A * 32768.0f)
					     : 32768;
			ToQ15(A, B, C, nzTA_q, nzTB_q, nzTC_q);
		} else {
			nzTA_q = _npA;
			nzTB_q = -_npB;
			nzTC_q = -_npC;
		}

		const int8_t(*idProf)[kProfN] = IdentityProfiles::Get(IdentityProfile);
		const int8_t* idCap	    = IdentityProfiles::GetCap(IdentityProfile);
		if(idProf) {
			float	 a    = expf(-(float)SampFrameLen / (_sampleRate * 0.04f));
			uint16_t bits = (frame.Phon >= 0 && frame.Phon < IdentityProfiles::kNumPhonFeatures) ? IdentityProfiles::kPhonFeatures[frame.Phon] : 0;
			for(int k = 0; k < IdentityProfiles::kNumFeatures; ++k) _idFeat[k] = a * _idFeat[k] + (1.0f - a) * (float)((bits >> k) & 1);

			// Fant higher-pole correction for neutral tract modes (2n-1)*500 Hz above F8, plus open-phase noise high-pass at 3 kHz
			if(_idHpcRate != _sampleRate) {
				_idHpcRate = _sampleRate;
				// constant bin spacing and pole density in Hz, so the fit resolves the same detail at any rate
				double span = 0.5 * _sampleRate / IdentityProfiles::kMaxHz;
				_idN	    = std::max(2, (int)std::lround((kProfS - 1) * span) + 1);
				_idP	    = std::max(2, (int)std::lround(IdentityProfiles::kLpcOrder * span));
				_idTrig.assign(4 * _idN, 0.0f);
				_idCorr.assign(_idN, 0.0f);
				_idLm.assign(_idN, 0.0f);
				_idHpc.assign(_idN, 0.0f);
				_idFixLog.assign(5 * _idN, 0.0f);
				_idWork.assign(4 * (_idP + 1), 0.0f);
				_lpcK.assign(_idP + 1, 0.0f);
				_lpcSt.assign(_idP + 1, 0.0f);
				_lpcDk.assign(_idP + 1, 0.0f);
				for(int j = 0; j < _idN; ++j) {
					double w	       = M_PI * j / (_idN - 1);
					_idTrig[j]	       = (float)cos(w);
					_idTrig[_idN + j]     = (float)sin(w);
					_idTrig[2 * _idN + j] = (float)cos(2 * w);
					_idTrig[3 * _idN + j] = (float)sin(2 * w);
				}
				_idFixInit = false;
				// the uniform-tube modes stop describing a real tract above 6 kHz, hold the correction there
				for(int j = 0; j < _idN; ++j) {
					double f = 0.5 * _sampleRate * j / (_idN - 1), acc = 0.0;
					if(f > 6000.0 && j > 0) {
						_idHpc[j] = _idHpc[j - 1];
						continue;
					}
					for(int n = 9; n < 49; ++n) {
						double fn = (2 * n - 1) * 500.0, re = 1.0 - (f / fn) * (f / fn), im = 0.15 * f / fn;
						acc -= 10.0 * log10(re * re + im * im);
					}
					_idHpc[j] = (float)acc;
				}
				double w = 2.0 * M_PI * 3000.0 / _sampleRate, c = cos(w), al = sin(w) / (2.0 * 0.7071), a0 = 1.0 + al;
				_idNoiseB[0] = (float)((1.0 + c) / 2.0 / a0);
				_idNoiseB[1] = (float)(-(1.0 + c) / a0);
				_idNoiseB[2] = _idNoiseB[0];
				_idNoiseB[3] = (float)(-2.0 * c / a0);
				_idNoiseB[4] = (float)((1.0 - al) / a0);
			}

			float  tab[kProfN];
			float* corr = _idCorr.data();
			const int n = _idN;
			for(int i = 0; i < kProfN; i += kStep) {
				float c = idProf[IdentityProfiles::kNumFeatures][i];
				for(int k = 0; k < IdentityProfiles::kNumFeatures; ++k) c += _idFeat[k] * idProf[k][i];
				c      = std::min(c, (float)idCap[i]) * IdentityProfiles::kDbStep;
				tab[i] = frame.Av > 0 ? c : 0.0f;
			}
			// profile grid spans 0 to kMaxHz, engine grid spans 0 to Nyquist
			for(int j = 0; j < n; ++j) {
				float x = (0.5f * _sampleRate * j / (n - 1)) / IdentityProfiles::kMaxHz * (kProfS - 1);
				int   i = (int)x;
				corr[j] = i >= kProfS - 1 ? 0.0f : tab[kStep * i] + (x - i) * (tab[kStep * (i + 1)] - tab[kStep * i]);
			}
			// Higher-pole correction voiced only, unvoiced frames have no table to offset it
			if(frame.Av > 0)
				for(int j = 0; j < n; ++j) corr[j] += _idHpc[j];

			LpcSection sec[3] = {{f1T_b0, f1T_b1, 0.0f, -f1TB, -f1TC}, {f2T_b0, f2T_b1, 0.0f, -f2TB, -f2TC}, {f3T_b0, f3T_b1, 0.0f, -f3TB, -f3TC}};
			// F4-F8 only change with voice or rate, recompute their responses when coefficients move
			const float fixKey[20] = {_f4b0, _f4b1, _f4B, _f4C, _f5cb0, _f5cb1, _f5cB, _f5cC, _f6cb0, _f6cb1, _f6cB, _f6cC,
						  _f7cb0, _f7cb1, _f7cB, _f7cC, _f8cb0, _f8cb1, _f8cB, _f8cC};
			if(!_idFixInit || !std::equal(fixKey, fixKey + 20, _idFixKey)) {
				std::copy(fixKey, fixKey + 20, _idFixKey);
				_idFixInit = true;
				for(int q = 0; q < 5; ++q) {
					LpcSection z = {fixKey[4 * q], fixKey[4 * q + 1], 0.0f, -fixKey[4 * q + 2], -fixKey[4 * q + 3]};
					for(int j = 0; j < n; ++j) _idFixLog[q * n + j] = SectionLogMag(z, _idTrig[j], _idTrig[n + j], _idTrig[2 * n + j], _idTrig[3 * n + j]);
				}
			}
			// Nasal pole and zero stay outside the fit (all-pole cannot make the zero), they filter the lattice input instead

			// Solved every second frame, coefficients ramp to each target over two frames
			if((_idSolveCount++ & 1) == 0) {
				float* kT = _idWork.data() + 3 * (_idP + 1);
				std::fill(kT, kT + _idP + 1, 0.0f);
				float  gT = 0.0f, gainLog = 0.0f;
				SolveIdentityLpc(sec, 3, _idFixLog.data(), 5, corr, _idTrig.data(), n, _idP, _idLm.data(), _idWork.data(), kT, gT, gainLog);
				// the profile shapes timbre, its long-term gain over the plain voice is removed over 1.5 s of voicing
				if(frame.Av > 0) {
					float ab     = expf(-2.0f * SampFrameLen / (_sampleRate * 1.5f));
					_idGainBias  = _idBiasInit ? ab * _idGainBias + (1.0f - ab) * gainLog : gainLog;
					_idBiasInit  = true;
				}
				gT *= expf(-_idGainBias);
				for(int i = 1; i <= _idP; ++i) _lpcDk[i] = (kT[i] - _lpcK[i]) / (2 * SampFrameLen);
				_lpcDg = (gT - _lpcG) / (2 * SampFrameLen);
			}
		}

		//  Per-sample interpolation deltas
		int32_t dVoiceAmp = (tVoiceAmp - _voiceAmp_q8) / SampFrameLen;
		int32_t dFricAmp  = (tFricAmp - _fricAmp_q8) / SampFrameLen;
		int32_t dAbAmp	  = (tAbAmp - _abAmp_q8) / SampFrameLen;
		int32_t dPAmp2	  = (tPAmp2 - _pAmp2_q8) / SampFrameLen;
		int32_t dPAmp3	  = (tPAmp3 - _pAmp3_q8) / SampFrameLen;
		int32_t dPAmp4	  = (tPAmp4 - _pAmp4_q8) / SampFrameLen;
		int32_t dPAmp5	  = (tPAmp5 - _pAmp5_q8) / SampFrameLen;
		int32_t dPAmp6	  = (tPAmp6 - _pAmp6_q8) / SampFrameLen;

		float	df1r = (f1T_r - _f1r) / SampFrameLen, df1cw = (f1T_cw - _f1cosw) / SampFrameLen;
		float	df2r = (f2T_r - _f2r) / SampFrameLen, df2cw = (f2T_cw - _f2cosw) / SampFrameLen;
		float	df3r = (f3T_r - _f3r) / SampFrameLen, df3cw = (f3T_cw - _f3cosw) / SampFrameLen;
		float	df1b0 = (f1T_b0 - _f1b0) / SampFrameLen, df1b1 = (f1T_b1 - _f1b1) / SampFrameLen;
		float	df2b0 = (f2T_b0 - _f2b0) / SampFrameLen, df2b1 = (f2T_b1 - _f2b1) / SampFrameLen;
		float	df3b0 = (f3T_b0 - _f3b0) / SampFrameLen, df3b1 = (f3T_b1 - _f3b1) / SampFrameLen;
		int32_t dNzA = (nzTA_q - _nzA) / SampFrameLen, dNzB = (nzTB_q - _nzB) / SampFrameLen, dNzC = (nzTC_q - _nzC) / SampFrameLen;
		int32_t dNasalNorm = (tNasalNorm_q15 - _nasalNorm_q15) / SampFrameLen;

		// Modulation targets (Q8 for depth/rate; Q15 for tremDepth/asp/tilt).
		int32_t tVibDepth  = (int32_t)frame.VibDepth * 256;
		int32_t tVibRate   = (int32_t)(frame.VibRate / 10.0f * 256.0f);
		int32_t tTremDepth = (int32_t)(frame.TremDepth / 100.0f * 32768.0f);
		int32_t tTremRate  = (int32_t)(frame.TremRate / 10.0f * 256.0f);
		int32_t tAsp	   = (int32_t)(frame.Aspiration / 100.0f * 32768.0f);
		int32_t tTilt	   = (int32_t)(((frame.Tilt / 100.0f) * 1.745625f - 0.7915625f) * 32768.0f);

		int32_t dVibDepth  = (tVibDepth - _vibDepth_q8) / SampFrameLen;
		int32_t dVibRate   = (tVibRate - _vibRate_q8) / SampFrameLen;
		int32_t dTremDepth = (tTremDepth - _tremDepth_q15) / SampFrameLen;
		int32_t dTremRate  = (tTremRate - _tremRate_q8) / SampFrameLen;
		int32_t dAsp	   = (tAsp - _asp_q15) / SampFrameLen;
		int32_t dTilt	   = (tTilt - _tilt_q15) / SampFrameLen;

		// OQ/tilt bias  computed once in float before the hot loop.
		float frameTiltBias = _voiceTiltBias;
		if(OQStressLink != 0 && frame.Effort > 0)
			frameTiltBias -= (frame.Effort / 100.0f) * (OQStressLink / 100.0f) * 0.275625f;
		if(OQF0Link != 0 && frame.F0 > 0) {
			float f0Hz  = (float)PitchToHz(frame.F0) + PitchOffsetHz;
			float f0Ref = BasePitchHz > 0 ? BasePitchHz : 100.0f;
			float ratio = std::max(0.0f, std::min(2.0f, (f0Hz - f0Ref) / f0Ref)) * 0.5f;
			frameTiltBias += ratio * (OQF0Link / 100.0f) * 0.275625f;
		}
		frameTiltBias		  = std::max(-0.8728125f, std::min(0.8728125f, frameTiltBias));
		int32_t frameTiltBias_q15 = (int32_t)(frameTiltBias * 32768.0f);
		// tilt values map to the source lowpass corner, fc = -kTiltCornerScaleHz * ln(value),
		// converted per frame and interpolated per sample
		auto tiltPole = [&](int32_t q) -> float {
			q = std::max((int32_t)2662, std::min((int32_t)31263, q));
			float fc = -kTiltCornerScaleHz * logf((float)q * (1.0f / 32768.0f));
			return std::min(0.995f, expf(-2.0f * (float)M_PI * fc / (float)_sampleRate));
		};
		float tiltD  = tiltPole(_tilt_q15 + frameTiltBias_q15);
		float dTiltD = (tiltPole(tTilt + frameTiltBias_q15) - tiltD) / SampFrameLen;

		// F0-dependent voicing gain compensation: cascade output climbs with F0,
		// so attenuate voiced excitation above a reference pitch to avoid clipping.
		float voiceF0Comp = 1.0f;
		{
			float	    f0Hz	 = (float)PitchToHz(frame.F0) + PitchOffsetHz;
			const float kF0CompRef	 = 220.0f; // pitch at/below which gain is unchanged
			const float kF0CompExp	 = 0.85f;  // attenuation slope in log-pitch
			const float kF0CompFloor = 0.40f;  // strongest attenuation allowed
			if(f0Hz > kF0CompRef) {
				voiceF0Comp = std::pow(kF0CompRef / f0Hz, kF0CompExp);
				if(voiceF0Comp < kF0CompFloor) voiceF0Comp = kF0CompFloor;
			}
		}

		float breathGainBase = _breathGain / 8192.0f;

		// breath high bank, retune to this frame's formants
		_breathBankN = 0;
		if(BreathAmt > 0) {
			const float fs	  = (float)_sampleRate;
			const float fz[5] = {(float)PitchToHz(AdjFormant((int16_t)(frame.F1 + _f1FreqOffset), 1)),
					     (float)PitchToHz(AdjFormant((int16_t)(frame.F2 + _f2FreqOffset), 2)),
					     (float)PitchToHz(AdjFormant((int16_t)(frame.F3 + _f3FreqOffset), 3)),
					     (float)PitchToHz(_f4cFreq), (float)PitchToHz(_f5cFreq)};
			const float bz[5] = {(float)frame.Bw1, (float)frame.Bw2, (float)frame.Bw3, (float)_f4cBW, (float)_f5cBW};
			float	    gain  = kBreathHighGain;
			for(int k = 0; k < 5; ++k, gain *= kBreathHighDecay) {
				float f = fz[k] + kBreathHighShift;
				if(f >= 0.45f * fs) continue; // band would sit at/above Nyquist
				float	    bw = std::max(kBreathHighBwMin, bz[k] * kBreathHighBwMul);
				float	    w = 2.0f * (float)M_PI * f / fs, al = std::sin(w) * bw / (2.0f * f), a0 = 1.0f + al;
				BreathBand& h = _breathBank[_breathBankN++];
				h.b0	      = al / a0;
				h.b2	      = -al / a0;
				h.a1	      = -2.0f * std::cos(w) / a0;
				h.a2	      = (1.0f - al) / a0;
				h.gain	      = gain;
			}
		}

		//  Per-sample loop
		for(int32_t sampCtr = SampFrameLen - 1; sampCtr >= 0; --sampCtr) {

			// Step all interpolated state.
			_voiceAmp_q8 += dVoiceAmp;
			_fricAmp_q8 += dFricAmp;
			_abAmp_q8 += dAbAmp;
			_pAmp2_q8 += dPAmp2;
			_pAmp3_q8 += dPAmp3;
			_pAmp4_q8 += dPAmp4;
			_pAmp5_q8 += dPAmp5;
			_pAmp6_q8 += dPAmp6;
			// Step F1-F3 in (r, cos) space  poles are always stable by construction.
			_f1r += df1r;
			_f1cosw += df1cw;
			_f2r += df2r;
			_f2cosw += df2cw;
			_f3r += df3r;
			_f3cosw += df3cw;
			// Step matched numerators; b0>|b1| region is convex so interpolants stay minimum-phase.
			_f1b0 += df1b0;
			_f1b1 += df1b1;
			_f2b0 += df2b0;
			_f2b1 += df2b1;
			_f3b0 += df3b0;
			_f3b1 += df3b1;
			// Derive float B/C for cascade; derive Q15 for F2/F3 parallel bank.
			float f1Bf = 2.0f * _f1r * _f1cosw, f1Cf = -_f1r * _f1r;
			float f2Bf = 2.0f * _f2r * _f2cosw, f2Cf = -_f2r * _f2r;
			float f3Bf = 2.0f * _f3r * _f3cosw, f3Cf = -_f3r * _f3r;
			_f2B = (int32_t)(f2Bf * 32768.0f);
			_f2C = (int32_t)(f2Cf * 32768.0f);
			_f2A = 32768 - _f2B - _f2C;
			_f3B = (int32_t)(f3Bf * 32768.0f);
			_f3C = (int32_t)(f3Cf * 32768.0f);
			_f3A = 32768 - _f3B - _f3C;
			_nzA += dNzA;
			_nzB += dNzB;
			_nzC += dNzC;
			_nasalNorm_q15 += dNasalNorm;
			_vibDepth_q8 += dVibDepth;
			_vibRate_q8 += dVibRate;
			_tremDepth_q15 += dTremDepth;
			_tremRate_q8 += dTremRate;
			_asp_q15 += dAsp;
			_tilt_q15 += dTilt;
			tiltD += dTiltD;
			_emphG += dEmphG;
			_emphComp += dEmphComp;

			// Vibrato: accumulate phase; look up sin; compute integer effF0Hz.
			// Phase increment = vibRate_q8 * 512 / sampleRate
			//   (vibRate_q8 = Hz*256; 512 = (1<<17)/256; gives increment in [0, 1<<17))
			_vibratoPhase_fp += (uint32_t)(_vibRate_q8 * 512u / (uint32_t)_sampleRate);
			int32_t sinVib = fp_sin(_vibratoPhase_fp); // Q15

			// vibratoHz = (vibDepth_q8/256) * (sinVib/32768) = vibDepth_q8*sinVib >> 23
			int32_t vibratoHz = (int32_t)((int64_t)_vibDepth_q8 * sinVib >> 23);

			int32_t effF0Hz = (int32_t)PitchToHz(frame.F0) + PitchOffsetHz + vibratoHz;
			if(effF0Hz < 20) effF0Hz = 20;

			// glottal rate uses fractional Hz from the pitch code
			// ramped linearly from the previous frame so integer Hz held per frame does not staircase the F0
			if(sampCtr == SampFrameLen - 1) {
				_f0PrevHz  = _f0FrameHz;
				_f0FrameHz = frame.F0 > 0
						 ? 25.0f * (float)(1 << ((frame.F0 & 0xF00) >> 8)) * std::pow(2.0f, (frame.F0 & 0xFF) / 256.0f)
						 : 0.0f;
				// lower drive lowers pitch
				_f0FrameHz *= 1.0f - 0.35f * (1.0f - _psDrive);
			}
			float f0Hz = _f0FrameHz;
			if(_f0PrevHz > 0.0f && _f0FrameHz > 0.0f) {
				float t = (float)(SampFrameLen - sampCtr) / (float)SampFrameLen;
				f0Hz	= _f0PrevHz + (_f0FrameHz - _f0PrevHz) * t;
			}
			f0Hz += (float)PitchOffsetHz + (float)((int64_t)_vibDepth_q8 * sinVib) / 8388608.0f;
			if(f0Hz < 20.0f) f0Hz = 20.0f;
			_glotPhaseInc = (int32_t)(f0Hz * (float)(1 << 24) / (float)_sampleRate);

			if(VoiceChorus != 0) {
				int32_t cF0Hz = (int32_t)PitchToHz((int16_t)(frame.F0 + VoiceChorus)) + PitchOffsetHz + vibratoHz;
				if(cF0Hz < 20) cF0Hz = 20;
				_chorusPhaseInc = (int32_t)((int64_t)cF0Hz * _phaseIncPerHz_q4 >> 4);
			}

			// Tremolo: accumulate phase; compute tremMod Q15 = 1 - depth*(0.5+0.5*sin).
			_tremoloPhase_fp += (uint32_t)(_tremRate_q8 * 512u / (uint32_t)_sampleRate);
			int32_t sinTrem = fp_sin(_tremoloPhase_fp); // Q15
			// 0.5 + 0.5*sin in Q15 = 16384 + sinTrem/2
			int32_t halfSin	    = 16384 + (sinTrem >> 1);
			int32_t tremMod_q15 = 32768 - (int32_t)(((int64_t)_tremDepth_q15 * halfSin) >> 15);

			// voiceAmpTrem Q8 = voiceAmp_q8 * tremMod_q15 >> 15
			int32_t voiceAmpTrem_q8 = (int32_t)(((int64_t)_voiceAmp_q8 * tremMod_q15) >> 15);

			float	cascadeInF = 0.0f, cascadeOutF = 0.0f;
			int32_t cascadeOut = 0;
			int32_t sampAB = 0, samp2 = 0, samp3 = 0, samp4 = 0, samp5 = 0, samp6 = 0;

			bool active = voiceAmpTrem_q8 > 0 || _fricAmp_q8 > 0 || _abAmp_q8 > 0 || _pAmp2_q8 > 0 || _pAmp3_q8 > 0 || _pAmp4_q8 > 0 || _pAmp5_q8 > 0 || _pAmp6_q8 > 0;
			// _asp_q15 excluded: aspGain is already gated by voiceAmpTrem_q8

			if(active) {
				if(voiceAmpTrem_q8 > 0) {
					// glotSample stays float: truncating it to int here quantized the
					// glottal pulse to ~voiceGain levels, so low VoicingGain produced a
					// coarse staircase = audible formant-colored noise. Matches float variant.
					float glotSample;

					if(_fryStallSamples > 0) _fryStallSamples--;
					int32_t prevPhase = _glotPhase;
					_glotPhase	  = (_fryStallSamples > 0 ? 0 : ((int32_t)(_glotPhaseInc * _instMul) + _glotPhase)) & 0xFFFFFF;

					if(_glotPhase < prevPhase) { // glottal cycle boundary
						_shimmerScale = 1.0f;
						if(Shimmer > 0) {
							float sd      = Shimmer * 0.002f;
							_shimmerScale = 1.0f + ((NextNoise() - 128) / 128.0f) * sd;
						}
						// Folds go irregular as drive nears phonation threshold, 0.14 + 0.06 (F0/F0 speaking)^2 kPa (Titze 1992).
						// Deviations correlate negatively cycle to cycle (Schoentgen 1995), so weak voice alternates into creak.
						{
							float f0Now = _glotPhaseInc * (float)_sampleRate / (float)(1 << 24);
							_f0Ref	    = _f0Ref <= 0.0f ? f0Now : 0.995f * _f0Ref + 0.005f * f0Now;
							float r	    = f0Now / std::max(1.0f, _f0Ref);
							float ratio = (0.14f + 0.06f * r * r) / 0.96f / std::max(0.05f, _psDrive);
							float st    = std::max(0.0f, std::min(1.0f, (ratio - 0.40f) / 0.35f));
							float c	    = 0.3f + 0.4f * st;
							float e1 = (NextNoise() - 128) / 74.0f, e2 = (NextNoise() - 128) / 74.0f;
							_instT	 = std::max(-0.4f, std::min(0.4f, -c * _instT + 0.15f * st * e1));
							_instA	 = std::max(-0.6f, std::min(0.6f, -c * _instA + 0.15f * st * e2));
							_instMul = 1.0f / (1.0f + _instT);
							_shimmerScale *= 1.0f + _instA;
						}
						if(Jitter > 0) {
							int32_t jr = (int32_t)(Jitter * 0.0005f * (1 << 24));
							_glotPhase = (_glotPhase + ((NextNoise() - 128) * jr >> 7)) & 0xFFFFFF;
						}
						if(FryAmount > 0 && (NextNoise() & 0xFF) < FryAmount) {
							int32_t period	 = _glotPhaseInc > 0
									       ? std::min((1 << 24) / _glotPhaseInc, (int32_t)1500)
									       : (int32_t)200;
							_fryStallSamples = (NextNoise() * period) >> 8;
							if(_fryStallSamples > 0) _glotPhase = 0;
						}
					}

					float	fryFactor = (FryAmount > 0) ? std::max(0.05f, 1.0f - FryAmount * 0.003f) : 1.0f;
					int32_t effNe	  = (int32_t)(_Ne_fp * fryFactor);

#ifdef SHARPVOX_SAMPLED_GLOT
					if(_useSampledGlot && _sgBufSize > 0) {
						_sgPhase += SgPitchShift ? (float)effF0Hz / _sgNatPitchHz : 1.0f;
						if(_sgPhase >= (float)_sgBufSize) _sgPhase -= (float)_sgBufSize;
						int32_t idx  = (int32_t)_sgPhase;
						float	frac = _sgPhase - (float)idx;
						int32_t idx1 = idx + 1 < _sgBufSize ? idx + 1 : 0;
						float	s    = _sgBuf[idx] + frac * (_sgBuf[idx1] - _sgBuf[idx]);
						glotSample   = s * _voiceGain_f;
					} else
#endif
					{
						int32_t phi = (int32_t)_glotPhase;
						glotSample  = GlotPulseBL(phi, effNe, _glotPhaseInc) * _voiceGain_f;
					}
#ifdef SHARPVOX_SAMPLED_GLOT
					if(VoiceChorus != 0 && !_useSampledGlot) {
#else
					if(VoiceChorus != 0) {
#endif
						_chorusPhase   = (_chorusPhaseInc + _chorusPhase) & 0xFFFFFF;
						int32_t phi2   = (int32_t)_chorusPhase;
						float	chorus = GlotPulseBL(phi2, _chorusNe_fp, _chorusPhaseInc) * _voiceGain_f;
						glotSample     = (glotSample + chorus) * 0.5f;
					}

#ifdef SHARPVOX_SAMPLED_GLOT
					if(Diplophonia > 0 && !_useSampledGlot) {
#else
					if(Diplophonia > 0) {
#endif
						_diploPhase  = (_diploPhase + (_glotPhaseInc >> 1)) & 0xFFFFFF;
						int32_t phiD = _diploPhase;
						glotSample += GlotPulseBL(phiD, effNe, _glotPhaseInc >> 1) * _voiceGain_f * (Diplophonia * 0.007f);
					}

					_emphLp += emphA * (glotSample - _emphLp);
					glotSample = (_emphLp + _emphG * (glotSample - _emphLp)) * _emphComp;

					float tiltedSample = (1.0f - tiltD) * glotSample + tiltD * _tiltPrev;
					_tiltPrev	   = tiltedSample;

					cascadeInF = tiltedSample * (float)voiceAmpTrem_q8 * (_shimmerScale / (256.0f * 8192.0f)) * voiceF0Comp;

					// Subglottal resonance (~350 Hz chest-cavity coupling).
					if(SubglottalAmt > 0) {
						float sg = fp_iir_f(_sgA, _sgB, _sgC, cascadeInF, _sgD1, _sgD2);
						cascadeInF += sg * (SubglottalAmt * 0.005f);
					}

					// Cycle-synchronous breathiness.
					if(BreathAmt > 0) {
						float openness = std::max(0.0f, glotSample);
						float n	       = (float)(NextNoise() - 128);
						float tilted   = n - kBreathTilt * _breathPrev;
						_breathPrev    = n;
						_breathExc     = tilted * openness * (voiceAmpTrem_q8 / 256.0f) * (BreathAmt * 0.00004f) * _noiseScale / 8192.0f;
						cascadeInF += _breathExc;
					}

					if(idProf) {
						float y = (float)(NextNoise() - 128);
						for(int q = 0; q < 2; ++q) {
							float o	       = _idNoiseB[0] * y + _idNoiseZ[q][0];
							_idNoiseZ[q][0] = _idNoiseB[1] * y - _idNoiseB[3] * o + _idNoiseZ[q][1];
							_idNoiseZ[q][1] = _idNoiseB[2] * y - _idNoiseB[4] * o;
							y		= o;
						}
						cascadeInF += y * std::max(0.0f, glotSample) * (voiceAmpTrem_q8 / 256.0f) * 0.0002f * _noiseScale / 8192.0f;
					}
				} else {
					if(_breathGain > 0)
						_glotPhase = (_glotPhaseInc + _glotPhase) & 0xFFFFFF;
					else {
						_glotPhase   = 0;
						_chorusPhase = 0;
					}
					cascadeInF = 0.0f;
				}

				// Aspiration / breath gating.
				float breathGainNow = breathGainBase * (voiceAmpTrem_q8 / 256.0f);
				if(breathGainNow > 0.0f && (_glotPhase >> 16) > _breathCycle)
					cascadeInF += (float)(NextNoise() - 128) * breathGainNow * _noiseScale / 2048.0f;

				if(_asp_q15 > 0) {
					float aspGain = (_asp_q15 / 32768.0f) * (voiceAmpTrem_q8 / 256.0f) * 0.5f;
					cascadeInF += (float)(NextNoise() - 128) * aspGain * _noiseScale / 8192.0f;
				}

				float nasalOut = 0.0f;
				bool hasSound = voiceAmpTrem_q8 > 0 || _fricAmp_q8 > 0 || breathGainNow > 0.0f || _asp_q15 > 0;
				if(hasSound) {
					// Frication noise into cascade.
					cascadeInF += (float)(NextNoise() - 128) * (_fricAmp_q8 / 256.0f) * _noiseScale / 8192.0f;

					// Nasal antiresonator (NZ): A=1 (same as float version; _nzA not applied here).
					cascadeOutF = cascadeInF + (_nzB / 32768.0f) * _nzD1 + (_nzC / 32768.0f) * _nzD2;
					_nzD2	    = _nzD1;
					_nzD1	    = cascadeInF;
					cascadeOutF *= (_nasalNorm_q15 / 32768.0f);

					// Nasal resonator (NP).
					cascadeOutF = fp_iir_f(32768, _npB, _npC, cascadeOutF, _npD1, _npD2);
					nasalOut    = cascadeOutF;

					// Identity path replaces F1-F8 with its lattice below
					if(!idProf) {
						// Cascade F1F5: matched one-zero resonators (Vicanek 2016), all-float.
						cascadeOutF = fp_iir_zff(_f1b0, _f1b1, f1Bf, f1Cf, cascadeOutF, _f1X1, _f1D1, _f1D2);
						cascadeOutF = fp_iir_zff(_f2b0, _f2b1, f2Bf, f2Cf, cascadeOutF, _f2X1, _f2D1, _f2D2);
						cascadeOutF = fp_iir_zff(_f3b0, _f3b1, f3Bf, f3Cf, cascadeOutF, _f3X1, _f3D1, _f3D2);
						cascadeOutF = fp_iir_zff(_f4b0, _f4b1, _f4B, _f4C, cascadeOutF, _f4X1, _f4D1, _f4D2);
						cascadeOutF = fp_iir_zff(_f5cb0, _f5cb1, _f5cB, _f5cC, cascadeOutF, _f5cX1, _f5cD1, _f5cD2);
						// Fixed cascade F6 higher-pole correction (Klatt 1980, 4900Hz/BW1000).
						cascadeOutF = fp_iir_zff(_f6cb0, _f6cb1, _f6cB, _f6cC, cascadeOutF, _f6cX1, _f6cD1, _f6cD2);
						// F7/F8 refill the >5kHz voiced envelope (Rabiner 1968 high poles).
						cascadeOutF = fp_iir_zff(_f7cb0, _f7cb1, _f7cB, _f7cC, cascadeOutF, _f7cX1, _f7cD1, _f7cD2);
						cascadeOutF = fp_iir_zff(_f8cb0, _f8cb1, _f8cB, _f8cC, cascadeOutF, _f8cX1, _f8cD1, _f8cD2);
					}
				}
				// Q6 conversion: truncating to Q0 here left a ~36 LSB output step
				// (OutputGain*4) heard as broadband hiss behind voiced speech.
				// breath high bank, in parallel with the cascade.
				if(_breathBankN > 0) {
					float hb = 0.0f;
					for(int32_t k = 0; k < _breathBankN; ++k) {
						BreathBand& h = _breathBank[k];
						float	    y = h.b0 * _breathExc + h.z1;
						h.z1	      = -h.a1 * y + h.z2;
						h.z2	      = h.b2 * _breathExc - h.a2 * y;
						hb += y * h.gain;
					}
					cascadeOutF += hb;
				}
				if(idProf) {
					for(int i = 1; i <= _idP; ++i) _lpcK[i] += _lpcDk[i];
					_lpcG += _lpcDg;
					if(hasSound) {
						float f = nasalOut * _lpcG;
						for(int i = _idP; i >= 1; --i) {
							f -= _lpcK[i] * _lpcSt[i - 1];
							_lpcSt[i] = _lpcK[i] * f + _lpcSt[i - 1];
						}
						_lpcSt[0]   = f;
						cascadeOutF = f * IdentityProfiles::GetGain(IdentityProfile);
						{
							// Piriform fossae, one antiresonance per side at c/4D (Dang & Honda 1997), broad pole keeps DC gain at 1
							if(_pfRate != _sampleRate) {
								_pfRate = _sampleRate;
								const float zbw = 450.0f;
								const float depth[2] = {1.8f, 2.0f};
								for(int k = 0; k < 2; ++k) {
									float fz = 35000.0f / (4.0f * depth[k]), w = 2.0f * (float)M_PI * fz / _sampleRate;
									float rz = expf(-(float)M_PI * zbw / _sampleRate), rp = expf(-(float)M_PI * 1200.0f / _sampleRate);
									_pfC[k][0] = -2.0f * rz * cosf(w); _pfC[k][1] = rz * rz;
									_pfC[k][2] = -2.0f * rp * cosf(w); _pfC[k][3] = rp * rp;
									_pfG[k] = (1.0f + _pfC[k][2] + _pfC[k][3]) / (1.0f + _pfC[k][0] + _pfC[k][1]);
									_pfS[k][0] = _pfS[k][1] = 0.0f;
								}
							}
							for(int k = 0; k < 2; ++k) {
								float x = cascadeOutF * _pfG[k], y = x + _pfS[k][0];
								_pfS[k][0] = _pfC[k][0] * x - _pfC[k][2] * y + _pfS[k][1];
								_pfS[k][1] = _pfC[k][1] * x - _pfC[k][3] * y;
								cascadeOutF = y;
							}
						}
					}
				}
				_breathExc = 0.0f;
				cascadeOut = (int32_t)(cascadeOutF * 64.0f);

				// Parallel bank noise. pink_fp / pink_float  32768 = 2^15 (from Q15 filter states),
				// so >>15 yields Q0 (float-scale), matching cascadeOut above.
				int32_t pink	      = NextPinkNoise_q15();
				int32_t parallelNoise = (int32_t)(((int64_t)pink * _noiseGain_q0) >> 15);

				// Parallel bank amplitudes.
				// Target: A_float * pAmp_float * noise  (Q0 result)
				// A_q15 * pAmp_q8 * noise >> 23  =  (A_float*32768) * (pAmp_float*256) * noise / (32768*256)
				//                                 =  A_float * pAmp_float * noise
				// Using >> 23 (not >>8 then /4096) preserves precision for small amplitudes.
				if(_abAmp_q8 > 0)
					sampAB = (int32_t)(((int64_t)parallelNoise * _abAmp_q8) >> 20);
				// _abAmp is frame.AB * speechVolume / 4096: >>20 = >>8(Q8) + >>12(4096)

				if(_pAmp2_q8 > 0) {
					int32_t in2 = (int32_t)(((int64_t)_f2A * _pAmp2_q8 * parallelNoise) >> 23);
					samp2	    = fp_iir(32768, _f2B, _f2C, in2, _f2pD1, _f2pD2);
				}
				if(_pAmp3_q8 > 0) {
					int32_t in3 = (int32_t)(((int64_t)_f3A * _pAmp3_q8 * parallelNoise) >> 23);
					samp3	    = fp_iir(32768, _f3B, _f3C, in3, _f3pD1, _f3pD2);
				}
				if(_pAmp4_q8 > 0) {
					int32_t in4 = (int32_t)(((int64_t)_f4pA * _pAmp4_q8 * parallelNoise) >> 23);
					samp4	    = fp_iir(32768, _f4pB, _f4pC, in4, _f4pD1, _f4pD2);
				}
				if(_pAmp5_q8 > 0) {
					int32_t in5 = (int32_t)(((int64_t)_f5pA * _pAmp5_q8 * parallelNoise) >> 23);
					samp5	    = fp_iir(32768, _f5pB, _f5pC, in5, _f5pD1, _f5pD2);
				}
				if(_pAmp6_q8 > 0) {
					int32_t in6 = (int32_t)(((int64_t)_f6pA * _pAmp6_q8 * parallelNoise) >> 23);
					samp6	    = fp_iir(32768, _f6pB, _f6pC, in6, _f6pD1, _f6pD2);
				}

				int32_t sample = cascadeOut + ((sampAB - samp3 + samp4 - samp5 + samp6 - samp2) << 6);

				// Pre-emphasis: y = x - a*x[n-1], a in Q15 (rate-compensated, see ctor)
				if(_hfEmph) {
					int32_t pe   = sample - (int32_t)(((int64_t)_preemphA_q15 * _preemphPrev) >> 15);
					_preemphPrev = sample;
					sample	     = (int32_t)(((int64_t)pe * _preemphScale_q12) >> 12);
				}

				// Output gain on Q6 sample: product is Q21, rounded >>19 lands at
				// the old x4 output scale but with 1 LSB steps instead of 4.
				int32_t out = (int32_t)(((int64_t)sample * _outputGain_q15 + (1 << 18)) >> 19);
				// soft knee above -3 dBFS so shouts and loud notes round off instead of clipping
				if(out > kKneeLevel || out < -kKneeLevel) {
					float over = (float)(std::abs(out) - kKneeLevel) / (INT16_MAX - kKneeLevel);
					int32_t lim = kKneeLevel + (int32_t)((INT16_MAX - kKneeLevel) * tanhf(over));
					out	    = out > 0 ? lim : -lim;
				}
				outputBuffer[offset++] = (int16_t)out;

			} else {
				_glotPhase	       = 0;
				_chorusPhase	       = 0;
				_preemphPrev	       = 0;
				outputBuffer[offset++] = 0;
			}
		}

		// Snap interpolated state to frame targets.
		// Integer delta truncation leaves small residuals (e.g. voiceAmp_q8=10 when
		// target=0), which keep 'active' true and generate faint noise during silence.
		_voiceAmp_q8   = tVoiceAmp;
		_fricAmp_q8    = tFricAmp;
		_abAmp_q8      = tAbAmp;
		_pAmp2_q8      = tPAmp2;
		_pAmp3_q8      = tPAmp3;
		_pAmp4_q8      = tPAmp4;
		_pAmp5_q8      = tPAmp5;
		_pAmp6_q8      = tPAmp6;
		_vibDepth_q8   = tVibDepth;
		_vibRate_q8    = tVibRate;
		_tremDepth_q15 = tTremDepth;
		_tremRate_q8   = tTremRate;
		_asp_q15       = tAsp;
		_tilt_q15      = tTilt;
		_f1r	       = f1T_r;
		_f1cosw	       = f1T_cw;
		_f2r	       = f2T_r;
		_f2cosw	       = f2T_cw;
		_f3r	       = f3T_r;
		_f3cosw	       = f3T_cw;
		_f1b0	       = f1T_b0;
		_f1b1	       = f1T_b1;
		_f2b0	       = f2T_b0;
		_f2b1	       = f2T_b1;
		_f3b0	       = f3T_b0;
		_f3b1	       = f3T_b1;
		// integer steps leave a remainder, unsnapped the zero drifts off the pole it cancels
		_nzA	       = nzTA_q;
		_nzB	       = nzTB_q;
		_nzC	       = nzTC_q;
		_nasalNorm_q15 = tNasalNorm_q15;
		// Keep F2/F3 Q15 in sync with snapped r/cos.
		_f2B = (int32_t)(2.0f * _f2r * _f2cosw * 32768.0f);
		_f2C = -(int32_t)(_f2r * _f2r * 32768.0f);
		_f2A = 32768 - _f2B - _f2C;
		_f3B = (int32_t)(2.0f * _f3r * _f3cosw * 32768.0f);
		_f3C = -(int32_t)(_f3r * _f3r * 32768.0f);
		_f3A = 32768 - _f3B - _f3C;
	}

} // namespace SharpVox
