#include "../include/Synthesizer.h"
#include "../include/stb_ds.h"
#include "../include/PhonemeDefs.h"
#include "../include/Tables.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define Synthesizer_kKneeLevel ((int32_t)23197) // -3 dBFS
#define Synthesizer_kOpenPhase ((int32_t)8388608) // folds open for half of cycle, 24 bit phase
#define Synthesizer_kNasalBW   ((int16_t)60)     // Hz
// breath (BreathAmt) shaping
// slow F0 flutter, three incommensurate sines (Klatt & Klatt 1990), sd in cents
#define Synthesizer_kFlutterCents 7.0f
static const float Synthesizer_kFlutterHz[3] = {12.7f, 7.1f, 4.7f};
#define Synthesizer_kBreathTilt	      0.95f   // first difference pre emphasis
#define Synthesizer_kBreathHighShift 5500.0f // Hz added to each formant
#define Synthesizer_kBreathHighBwMul 3.0f    // bank bandwidth = formant BW x this
#define Synthesizer_kBreathHighBwMin 600.0f  // Hz
#define Synthesizer_kBreathHighGain  0.0015f // bank level re the cascade breath
#define Synthesizer_kBreathHighDecay 0.9f    // per resonator gain step (F1 copy strongest)

// zeroed stb_ds array of n floats
static void Synthesizer_Assign(float** a, size_t n) {
    arrsetlen(*a, n);
    if(n > 0) {
        memset(*a, 0, n * sizeof(float));
    }
}

// element-wise ==, so -0.0 equals 0.0 and NaN never matches
static bool Synthesizer_KeyEqual(const float* a, const float* b) {
    for(int i = 0; i < 20; ++i) {
        if(!(a[i] == b[i])) {
            return false;
        }
    }
    return true;
}

static float Synthesizer_ResonatorNoiseGain(float hz, float bw, float fs);
static void Synthesizer_InitFixedFormants(SynthesizerState* s);

static float Synthesizer_NoiseComp(const SynthesizerState* s, int16_t pitchCode, int16_t bwv, float levelDb) {
    float hz = (float)Frame_PitchToHz(pitchCode);
    return powf(10.0f, levelDb / 20.0f) * hz * sqrtf((float)M_PI / (float)bwv) / Synthesizer_ResonatorNoiseGain(hz, (float)bwv, (float)s->_internalRate);
}

// tilt values map to the source lowpass corner, fc = -kTiltCornerScaleHz * ln(value)
static float Synthesizer_TiltPole(const SynthesizerState* s, int32_t q) {
    q = MaxI((int32_t)2662, MinI((int32_t)31263, q));
    float fc = -Synthesizer_kTiltCornerScaleHz * logf((float)q * (1.0f / 32768.0f));
    return fminf(0.995f, expf(-2.0f * (float)M_PI * fc / (float)s->_sampleRate));
}

enum { kProfS = IdentityProfiles_kSolveBins, kProfN = IdentityProfiles_kNumBins, kStep = IdentityProfiles_kSolveStep };

// Power response of one section, terms in x = 1 - cos w keep precision near DC
typedef struct Synthesizer_LpcPower {
    float n0, n1, t, g, h;
} Synthesizer_LpcPower;

static Synthesizer_LpcPower Synthesizer_SectionPower(float b0, float b1, float a1, float a2) {
    float dc = b0 + b1, m = 1.0f - a2;
    return (Synthesizer_LpcPower){dc * dc, -2.0f * b0 * b1, 1.0f + a2 + a1, 1.0f + a2, m * m};
}

static inline float Synthesizer_PowerNum(const Synthesizer_LpcPower* z, float x) { return z->n0 + z->n1 * x; }

static inline float Synthesizer_PowerDen(const Synthesizer_LpcPower* z, float x) {
    float re = z->t - z->g * x;
    return re * re + z->h * x * (2.0f - x);
}

// Cubic for the fraction with exponent bits set directly, within 0.0004 dB. Floor keeps the exponent valid
static inline float Synthesizer_DbToPower(float db) {
    float x = fmaxf(db, -300.0f) * 0.332192809f + 127.0f;
    int32_t i = (int32_t)x;
    float f = x - (float)i;
    union { int32_t i; float f; } u = {i << 23};
    return u.f * (0.99992486f + f * (0.69583282f + f * (0.22606716f + f * 0.07802460f)));
}

// All-pole fit of cascade response times correction, via power spectrum autocorrelation and Levinson.
// Fixed sections arrive as a precomputed power response, trig holds rows of cos w and 1 - cos w over n bins (w 0 to pi), work 3 * (p + 1)
static void Synthesizer_SolveIdentityLpc(const Synthesizer_LpcPower* sec, int ns, const float* fixPower, const float* corrDb, const float* trig,
              int n, int p, float lag, float* power, float* work, float* kOut, float* gOut, float* gainLog) {
    const float *cosw = trig, *versin = trig + n;
    float mx = 0.0f, ec = 0.0f, eu = 0.0f;
    for(int j = 0; j < n; ++j) {
        float x = versin[j], num = fixPower[j], den = 1.0f;
        for(int q = 0; q < ns; ++q) {
            num *= Synthesizer_PowerNum(&sec[q], x);
            den *= Synthesizer_PowerDen(&sec[q], x);
        }
        float plain = num / den;
        power[j]    = plain * Synthesizer_DbToPower(corrDb[j]);
        eu += plain;
        ec += power[j];
        mx = fmaxf(mx, power[j]);
    }
    // power the correction adds over the uncorrected response, in nepers of amplitude
    *gainLog = 0.5f * logf(fmaxf(ec, 1e-30f) / fmaxf(eu, 1e-30f));
    // floor at -80 dB keeps the fit away from deep notches, levels taken relative to the peak
    float *r = work, *a = work + p + 1, *tmp = work + 2 * (p + 1);
    float scale = 1.0f / fmaxf(mx, 1e-30f);
    for(int i = 0; i < 3 * (p + 1); ++i) work[i] = 0.0f;
    for(int j = 0; j < n; ++j) {
        float pw = fmaxf(power[j] * scale, 1.02e-8f) * ((j == 0 || j == n - 1) ? 0.5f : 1.0f);
        float c = cosw[j], cPrev = 1.0f, cCur = c;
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
    // Gaussian lag window keeps detailed corrections from sharpening the poles
    for(int k = 1; lag > 0.0f && k <= p; ++k) r[k] *= expf(-0.5f * lag * lag * k * k);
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
    *gOut = sqrtf(mx * fmaxf(e / (n - 1), 1e-30f));
}

// Inputs of the tone prediction, both sides weigh the same at a phoneme boundary so none of them steps
static void Synthesizer_PredictorKeys(const Frame* f, const float formant[3], float* x) {
    enum { kNumMarks = IdentityProfiles_kNumFeatures + 1 }; // features then stress
    float		      mark[3][kNumMarks];
    const int16_t phon[3] = {f->Phon, f->PrevPhon, f->NextPhon};
    for(int i = 0; i < 3; ++i) {
        const uint16_t bits = phon[i] >= 0 && phon[i] < IdentityProfiles_kNumPhonFeatures ? IdentityProfiles_kPhonFeatures[phon[i]] : 0;
        for(int k = 0; k < IdentityProfiles_kNumFeatures; ++k) mark[i][k] = (float)((bits >> k) & 1);
        mark[i][kNumMarks - 1] = (float)((f->StressBits >> i) & 1);
    }
    // 40 ms pull of each neighbour
    const float before = expf(-(f->FramesDone + 0.5f) / 8.0f), after = expf(-(f->FramesLeft + 0.5f) / 8.0f);
    const float level = log2f(f->Av + 1.0f) / 4.0f;
    for(int k = 0; k < kNumMarks; ++k) {
        const float cur = mark[0][k], prev = mark[1][k], next = mark[2][k];
        const float eased = cur + 0.5f * before * (prev - cur) + 0.5f * after * (next - cur);
        *x++ = eased;
        *x++ = eased * formant[1];
        *x++ = eased * level;
        *x++ = cur * after + prev * before;
        *x++ = next * after + cur * before;
    }
    for(int i = 0; i < 3; ++i) *x++ = formant[i];
    *x++ = formant[0] * formant[0];
    *x++ = formant[1] * formant[1];
    *x++ = formant[0] * formant[1];
    *x++ = level;
    *x++ = level * level;
    const int16_t amp[7] = {f->Af, f->A2, f->A3, f->A4, f->A5, f->A6, f->AB};
    for(int i = 0; i < 7; ++i) *x++ = log2f(amp[i] + 1.0f) / 4.0f;
    *x++ = fminf(1.0f, f->Drive / 100.0f);
    // pitch in octaves re 100 Hz, held to the trained range so singing does not extrapolate
    *x++ = f->F0 > 0 ? fminf(0.66f, fmaxf(-0.33f, f->F0 / 256.0f - 2.0f)) : 0.0f;
    *x = 1.0f;
}

// Adds the predicted correction to corrDb and keeps it per bin in nepers of power
static void Synthesizer_AddPrediction(SynthesizerState* s, const IdentityProfiles_Predictor* pred, const float* keys, float* corrDb) {
    float cep[IdentityProfiles_kNumCepstra] = {0.0f};
    for(int i = 0; i < IdentityProfiles_kNumKeys; ++i)
        for(int k = 0; k < IdentityProfiles_kNumCepstra; ++k) cep[k] += keys[i] * pred->Weights[i][k];
    for(int k = 0; k < IdentityProfiles_kNumCepstra; ++k) cep[k] *= pred->Step[k];
    // Clenshaw sum of the cosine series, a few bins side by side
    enum { kLanes = 8 };
    for(int j = 0; j < s->_idN; j += kLanes) {
        const int m = MinI(kLanes, s->_idN - j);
        float	  c[kLanes] = {0.0f}, b1[kLanes] = {0.0f}, b2[kLanes] = {0.0f};
        for(int i = 0; i < m; ++i) c[i] = 2.0f * s->_idWarp[j + i];
        for(int k = IdentityProfiles_kNumCepstra - 1; k > 0; --k) {
            for(int i = 0; i < kLanes; ++i) {
                const float b = cep[k] + c[i] * b1[i] - b2[i];
                b2[i] = b1[i];
                b1[i] = b;
            }
        }
        for(int i = 0; i < m; ++i) {
            s->_idAdd[j + i] = cep[0] + 0.5f * c[i] * b1[i] - b2[i];
            corrDb[j + i] += 4.343f * s->_idAdd[j + i];
        }
    }
}

// Voicing rises before a voiced fricative ends, fricative tone on it chirps
static void Synthesizer_TonePastFricative(Frame* f) {
    enum { kFricative = 0x400, kVoiced = 0x800, kStop = 0x200, kLeadFrames = 4 };
    if(f->Phon < 0 || f->Phon >= IdentityProfiles_kNumPhonFeatures || f->NextPhon < 0 || f->NextPhon >= IdentityProfiles_kNumPhonFeatures) return;
    const uint16_t cur = IdentityProfiles_kPhonFeatures[f->Phon], next = IdentityProfiles_kPhonFeatures[f->NextPhon];
    if(f->FramesLeft >= kLeadFrames || (cur & (kFricative | kVoiced)) != (kFricative | kVoiced) || (next & (kFricative | kVoiced | kStop)) != kVoiced) return;
    f->PrevPhon   = f->Phon;
    f->Phon	      = f->NextPhon;
    f->StressBits = (uint8_t)((f->StressBits & 4) | (f->StressBits & 1) << 1 | f->StressBits >> 2);
    f->FramesDone = 0;
    f->FramesLeft = 20; // next length unknown
}

// Boost shrinks as level passes usual and stays within kCeilingDb of target
static void Synthesizer_AddTone(SynthesizerState* s, const IdentityProfiles_Predictor* pred, const float* keys, const Synthesizer_LpcPower* sec, float* corrDb) {
    enum { kPoints = IdentityProfiles_kNumTonePoints, kPerMark = 5, kStop = 9, kFricative = 10, kFormants = 70 };
    static const float kHalfBandHz = 250.0f, kCeilingDb = 4.0f, kMaxDb = 9.0f;
    const int16_t*	   hz	 = IdentityProfiles_kToneHz;
    const float	   binHz = 0.5f * s->_sampleRate / (s->_idN - 1);
    float*		   env	 = s->_idPower; // free until the solve fills it
    float		   low	 = 0.0f;
    int		   numLow = 0;
    const int	   last	 = MinI((int)((hz[kPoints - 1] + kHalfBandHz) / binHz), s->_idN - 1);
    for(int j = (int)(200.0f / binHz); j <= last; ++j) {
        const float x = s->_idTrig[s->_idN + j];
        float	    num = s->_idFixPower[j], den = 1.0f;
        for(int q = 0; q < 3; ++q) {
            num *= Synthesizer_PowerNum(&sec[q], x);
            den *= Synthesizer_PowerDen(&sec[q], x);
        }
        env[j] = 10.0f * log10f(fmaxf(num / den, 1e-20f)) + corrDb[j];
        if(j * binHz > 200.0f && j * binHz < 1000.0f) {
            low += env[j];
            ++numLow;
        }
    }
    low /= MaxI(1, numLow);

    float want[kPoints] = {0.0f}, usual[kPoints] = {0.0f};
    for(int i = 0; i < IdentityProfiles_kNumShapeKeys; ++i) {
        const int   f = i - IdentityProfiles_kNumFeatures;
        const float x = f < 0 ? keys[kPerMark * i] : f < 6 ? keys[kFormants + f] : 1.0f;
        for(int k = 0; k < kPoints; ++k) {
            want[k] += x * pred->ToneStep * pred->Tone[i][k];
            usual[k] += x * pred->UsualStep * pred->Usual[i][k];
        }
    }
    // fades out over stops and fricatives
    const float open = fmaxf(0.0f, 1.0f - keys[kPerMark * kStop] - keys[kPerMark * kFricative]);
    for(int k = 0; k < kPoints; ++k) {
        const int from = (int)((hz[k] - kHalfBandHz) / binHz), to = MinI((int)((hz[k] + kHalfBandHz) / binHz), s->_idN - 1);
        float	  add = 0.0f;
        if(from <= to) {
            float level = 0.0f;
            for(int j = from; j <= to; ++j) level += env[j];
            const float over = level / (to - from + 1) - low - usual[k], tone = fmaxf(-kMaxDb, fminf(kMaxDb, want[k]));
            add = tone - fmaxf(0.0f, fminf(over, fmaxf(tone, 0.0f)));
            add = open * (add - fmaxf(0.0f, over + add - tone - kCeilingDb));
        }
        s->_idTone[k] += 0.5f * (add - s->_idTone[k]);
    }
    int k = 0;
    for(int j = (int)(900.0f / binHz) + 1; j < s->_idN; ++j) {
        const float at = j * binHz;
        while(k < kPoints - 2 && at > hz[k + 1]) ++k;
        const float x = fmaxf(0.0f, fminf(1.0f, (at - hz[k]) / (hz[k + 1] - hz[k])));
        corrDb[j] += fminf(1.0f, (at - 900.0f) / 200.0f) * (s->_idTone[k] + x * (s->_idTone[k + 1] - s->_idTone[k]));
    }
}

// Few poles land under 500 Hz, wide bands with fixed poles make up what the fit misses there
static void Synthesizer_SetLowBands(SynthesizerState* s, bool voiced, float gain) {
    static const float kFreq[3] = {110.0f, 225.0f, 390.0f}, kBw[3] = {110.0f, 130.0f, 190.0f};
    const float*	 a = s->_idWork + s->_idP + 1;
    for(int b = 0; b < 3; ++b) {
        const float w = 2.0f * (float)M_PI * kFreq[b] / s->_sampleRate, t = tanf((float)M_PI * kBw[b] / s->_sampleRate);
        s->_lowC[b][0] = t / (1.0f + t);
        s->_lowC[b][1] = 2.0f * cosf(w) / (1.0f + t);
        s->_lowC[b][2] = (1.0f - t) / (1.0f + t);
        float g = 0.0f;
        if(voiced) {
            const float x  = kFreq[b] * 2.0f * (s->_idN - 1) / s->_sampleRate;
            const int   j  = MinI((int)x, s->_idN - 2);
            float	    re = 1.0f, im = 0.0f, want = s->_idPower[j] + (x - j) * (s->_idPower[j + 1] - s->_idPower[j]);
            for(int i = 1; i <= s->_idP; ++i) {
                re += a[i] * cosf(w * i);
                im -= a[i] * sinf(w * i);
            }
            g = fminf(1.0f, fmaxf(-0.6f, sqrtf(want * (re * re + im * im)) / fmaxf(gain, 1e-9f) - 1.0f));
        }
        s->_lowDg[b] = (g - s->_lowG[b]) / (2 * s->SampFrameLen);
    }
}

static inline float Synthesizer_LowBands(SynthesizerState* s, float in) {
    float out = in;
    for(int b = 0; b < 3; ++b) {
        const float v  = s->_lowC[b][0] * in + s->_lowZ[b][0];
        s->_lowZ[b][0] = s->_lowC[b][1] * v + s->_lowZ[b][1];
        s->_lowZ[b][1] = -s->_lowC[b][0] * in - s->_lowC[b][2] * v;
        s->_lowG[b] += s->_lowDg[b];
        out += s->_lowG[b] * v;
    }
    return out;
}

// Sin LUT: 512 entries, Q1
// Phase [0, 1<<17) maps to [0, 2); index = phase >> 8.

static int16_t s_sin_lut[512];
static bool    s_sin_lut_ready = false;

static void Synthesizer_InitSinLut(void) {
    if(s_sin_lut_ready) return;
    for(int i = 0; i < 512; i++) {
        s_sin_lut[i] = (int16_t)(32767.0f * sinf(2.0f * (float)M_PI * i / 512.0f));
    }
    s_sin_lut_ready = true;
}

static inline int32_t Synthesizer_fp_sin(uint32_t phase) {
    return s_sin_lut[(phase >> 8) & 511];
}

//  Q15 coefficient helper

static void Synthesizer_ToQ15(float A, float B, float C,
                   int32_t* Aq, int32_t* Bq, int32_t* Cq) {
    *Aq = (int32_t)(A * 32768.0f);
    *Bq = (int32_t)(B * 32768.0f);
    *Cq = (int32_t)(C * 32768.0f);
}

//  IIR step: Q15 coefficients x Q0 delay taps
// Equivalent to float: out = A*x + B*d1 + C*d2.
// Products Q15*Q0 = Q15; shift right 15 gives Q0 result.

static inline int32_t Synthesizer_fp_iir(int32_t A, int32_t B, int32_t C,
                 int32_t x, int32_t* d1, int32_t* d2) {
    int64_t acc = (int64_t)A * x + (int64_t)B * *d1 + (int64_t)C * *d2;
    int32_t y   = (int32_t)(acc >> 15);
    *d2	    = *d1;
    *d1	    = y;
    return y;
}

// Cascade IIR with float delay taps  avoids integer quantization artifacts
// at high sample rates where pole radii approach 1.  Q15 coefficients are
// converted to float inline; the cost is negligible vs. the synthesis loop.
static inline float Synthesizer_fp_iir_f(int32_t A, int32_t B, int32_t C,
                 float x, float* d1, float* d2) {
    static const float k = 1.0f / 32768.0f;
    float		   y = A * k * x + B * k * *d1 + C * k * *d2;
    *d2		     = *d1;
    *d1		     = y;
    return y;
}

// Matched one-zero resonator step (Vicanek 2016): numerator b0 + b1*z^-1
// over the classic Klatt pole pair. x1 holds the previous input sample.
static inline float Synthesizer_fp_iir_zff(float b0, float b1, float B, float C,
                   float x, float* x1, float* d1, float* d2) {
    float y = b0 * x + b1 * *x1 + B * *d1 + C * *d2;
    *x1	= x;
    *d2	= *d1;
    *d1	= y;
    return y;
}

// KLGLOTT88 flow tau^2*(1-tau) blended with the legacy pulse; kGlotTilt sets
// brightness (0 = full bass/-6 dB/oct, higher lifts 1-3 kHz presence).
static const float Synthesizer_kGlotTilt = 0.10f;
static inline float Synthesizer_GlotPulse(float tau, float w) {
    return (1.0f - w) * (tau * tau * (1.0f - tau)) + w * (tau * (0.33333333f - tau * 0.5f));
}

// Above kPulseRefHz stiffer folds close faster against the period, so the closing share shrinks,
// the open quotient grows and the closure step keeps its share of the highs (rates per octave).
#define Synthesizer_kPulseRefHz	   120.0f
#define Synthesizer_kCloseShareRate 0.6f
#define Synthesizer_kOqRate	   0.25f
#define Synthesizer_kStepRate	   1.5f

// polyBLEP band-limited value-step correction (t = phase distance in [0,1), dt = f0/fs).
// Scale by step/2 at the call site.
static inline float Synthesizer_PolyBlep(float t, float dt) {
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
static inline float Synthesizer_PolyBlamp(float t, float dt) {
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
// k scales the closing share of the open phase, w is the step weight
static inline float Synthesizer_GlotPulseBL(int32_t phi, int32_t ne, int32_t phaseInc, float k, float w) {
    float s  = 0.0f;
    float tc = (float)ne * (1.0f / 3.0f) * k, to = (float)ne - tc;
    if(phi < ne) {
        float u = (float)phi;
        s	= Synthesizer_GlotPulse(u < to ? (2.0f / 3.0f) * u / to : (2.0f / 3.0f) + (1.0f / 3.0f) * (u - to) / tc, w);
    }
    float dt = (float)phaseInc * (1.0f / 16777216.0f);
    if(dt > 0.0f && dt < 1.0f) {
        float tCl   = (float)((phi - ne) & 0xFFFFFF) * (1.0f / 16777216.0f);
        float tOn   = (float)(phi & 0xFFFFFF) * (1.0f / 16777216.0f);
        float invOq = 16777216.0f / (float)ne;
        s += (w / 12.0f) * Synthesizer_PolyBlep(tCl, dt) + (1.0f - w / 3.0f) * (invOq / k) * Synthesizer_PolyBlamp(tCl, dt) - (w / 3.0f) * (16777216.0f * (2.0f / 3.0f) / to) * Synthesizer_PolyBlamp(tOn, dt);
    }
    return s;
}

void Synthesizer_Init(SynthesizerState* s, int32_t sampleRate) {
    memset(s, 0, sizeof(*s));
    if(sampleRate < Synthesizer_kMinSampleRate || sampleRate > Synthesizer_kMaxSampleRate) {
        sampleRate = sampleRate < Synthesizer_kMinSampleRate ? Synthesizer_kMinSampleRate : Synthesizer_kMaxSampleRate;
    }

    Synthesizer_InitSinLut();

    s->_sampleRate   = sampleRate;
    s->_internalRate = sampleRate;
    // White noise PSD in-band falls as 1/fs, so amplitude must rise as
    // sqrt(fs) to keep noise loudness rate-invariant through fixed-Hz filters.
    s->_noiseScale = sqrtf((float)sampleRate * Synthesizer_kNoisePowerPerHz);
    s->_outputGain   = 4.10f;
    s->_speechVolume = 150.0f;
    s->_hfEmph	      = true;

    s->_outputGain_q15 = (int32_t)(s->_outputGain * 32768.0f);
    s->_noiseGain_q0	= 0; // set in SetVoice

    // Pre-emphasis zero, rate-compensated so its corner stays at ~107 Hz.
    // A fixed 0.97 puts the zero at a fixed fraction of Nyquist, which costs
    // ~1.5 dB of 2-4 kHz energy per doubling of rate.
    s->_preemphA_q15 = (int32_t)(exp(-2.0 * M_PI * Synthesizer_kPreemphCornerHz / sampleRate) * 32768.0 + 0.5);

    // The differentiator's passband gain falls as 1/fs with the corner fixed
    // in Hz, normalising to unity gain at a fixed frequency makes the output level rate-invariant.
    s->_preemphScale_q12 = (int32_t)(4096.0 * sampleRate / (2.0 * M_PI * Synthesizer_kPreemphUnityHz) + 0.5);

    for(int k = 0; k < 3; ++k) {
        s->_flutterInc[k]   = (uint32_t)(Synthesizer_kFlutterHz[k] * 4294967296.0 / sampleRate);
        s->_flutterPhase[k] = (uint32_t)k * 0x55555555u;
    }

    double	rawLen = sampleRate * Synthesizer_kFrameMs / 1000.0;
    int32_t len    = (int32_t)floor(rawLen + 0.5);
    if(len < 2) len = 2;
    s->SampFrameLen = len;
    s->BaseFrameLen = len;

    // Fixed subglottal resonator ~350 Hz / BW 80.
    {
        float A, B, C;
        Synthesizer_Calc_Pole_Coefficients(s, &A, &B, &C, Frame_HzToPitch(350), 80, 50);
        Synthesizer_ToQ15(A, B, C, &s->_sgA, &s->_sgB, &s->_sgC);
    }

    // Zero-initialise IIR coefficients.
    s->_f2A = s->_f2B = s->_f2C = 0;
    s->_f3A = s->_f3B = s->_f3C = 0;
    s->_f4b0 = s->_f4b1 = s->_f4B = s->_f4C = 0.0f;
    s->_f5cb0 = s->_f5cb1 = s->_f5cB = s->_f5cC = 0.0f;
    s->_f6cb0 = s->_f6cb1 = s->_f6cB = s->_f6cC = 0.0f;
    s->_f7cb0 = s->_f7cb1 = s->_f7cB = s->_f7cC = 0.0f;
    s->_f8cb0 = s->_f8cb1 = s->_f8cB = s->_f8cC = 0.0f;
    s->_f4pA = s->_f4pB = s->_f4pC = 0;
    s->_f5pA = s->_f5pB = s->_f5pC = 0;
    s->_f6pA = s->_f6pB = s->_f6pC = 0;
    s->_nzA = s->_nzB = s->_nzC = 0;
    s->_npA = s->_npB = s->_npC = 0;

    // Cascade F1-F3 physical interpolation state: neutral (pole at origin, unity numerator).
    s->_f1r	= 0.0f;
    s->_f1cosw = 1.0f;
    s->_f2r	= 0.0f;
    s->_f2cosw = 1.0f;
    s->_f3r	= 0.0f;
    s->_f3cosw = 1.0f;
    s->_f1b0	= 1.0f;
    s->_f1b1	= 0.0f;
    s->_f2b0	= 1.0f;
    s->_f2b1	= 0.0f;
    s->_f3b0	= 1.0f;
    s->_f3b1	= 0.0f;

    // Zero-initialise delay taps and filter state.
    s->_f1D1 = s->_f1D2 = 0;
    s->_f2D1 = s->_f2D2 = 0;
    s->_f3D1 = s->_f3D2 = 0;
    s->_f4D1 = s->_f4D2 = 0;
    s->_f5cD1 = s->_f5cD2 = 0;
    s->_f6cD1 = s->_f6cD2 = 0;
    s->_f7cD1 = s->_f7cD2 = 0;
    s->_f8cD1 = s->_f8cD2 = 0;
    s->_f1X1 = s->_f2X1 = s->_f3X1 = s->_f4X1 = s->_f5cX1 = s->_f6cX1 = s->_f7cX1 = s->_f8cX1 = 0.0f;
    s->_f2pD1 = s->_f2pD2 = 0;
    s->_f3pD1 = s->_f3pD2 = 0;
    s->_f4pD1 = s->_f4pD2 = 0;
    s->_f5pD1 = s->_f5pD2 = 0;
    s->_f6pD1 = s->_f6pD2 = 0;
    s->_nzD1 = s->_nzD2 = 0;
    s->_npD1 = s->_npD2 = 0;
    s->_sgD1 = s->_sgD2 = 0;
    s->_preemphPrev  = 0;
    s->_tiltPrev     = 0;
    s->_breathPrev   = 0.0f;
    s->_breathExc    = 0.0f;
    s->_breathBankN  = 0;
    memset(s->_breathBank, 0, sizeof(s->_breathBank));

    s->_voiceAmp_q8 = s->_fricAmp_q8 = s->_abAmp_q8 = 0;
    s->_hissPlace = 0;
    s->_hissAmp = s->_hissD1 = s->_hissD2 = s->_hissX1 = s->_hissX2 = 0;
    s->_pAmp2_q8 = s->_pAmp3_q8 = s->_pAmp4_q8 = s->_pAmp5_q8 = s->_pAmp6_q8 = 0;
    s->_nasalNorm_q15						  = 32768;

    s->_glotPhase = s->_glotPhaseInc = 0;
    s->_voiceGain_f	      = 0.0f;

    s->_shimmerScale	 = 1.0f;
    s->_diploScale	 = 1.0f;
    s->_cycleCount	 = 0;
    s->_fryStallSamples = 0;
    s->_diploPhase	 = 0;
    s->_psDrive = 1.0f, s->_f0Ref = 0.0f, s->_instT = 0.0f, s->_instA = 0.0f, s->_instMul = 1.0f;
    s->_emphLp = 0.0f, s->_emphG = 1.0f, s->_emphComp = 1.0f;

    s->_vibratoPhase_fp = 0;
    s->_tremoloPhase_fp = 0;
    s->_vibDepth_q8	 = 0;
    s->_vibRate_q8	 = 0;
    s->_tremDepth_q15	 = 0;
    s->_tremRate_q8	 = 0;
    s->_asp_q15	 = 0;
    s->_tilt_q15	 = 0;

    s->_pink0 = s->_pink1 = s->_pink2 = s->_pink3 = s->_pink4 = s->_pink5 = s->_pink6 = 0;

    {
        // pink filter poles (Hz) and gains, the gain is scaled by sqrt(1-p^2) to hold each band's power
        const float fc[] = {4.0030f, 23.5212f, 110.5123f, 502.8682f, 2098.0291f, 955.7191f};
        const float gc[] = {1.1630260f, 0.6506146f, 0.6227295f, 0.6219949f, 0.6381403f, 0.0260753f};
        int32_t*    pq[] = {&s->_pnP0q15, &s->_pnP1q15, &s->_pnP2q15, &s->_pnP3q15, &s->_pnP4q15, &s->_pnP5mq15};
        int32_t*    gq[] = {&s->_pnG0q15, &s->_pnG1q15, &s->_pnG2q15, &s->_pnG3q15, &s->_pnG4q15, &s->_pnG5q15};
        for(int i = 0; i < 6; i++) {
            float p = expf(-2.0f * (float)M_PI * fc[i] / (float)sampleRate);
            float g = gc[i] * sqrtf(1.0f - p * p);
            *pq[i]	= (int32_t)(p * 32768.0f);
            *gq[i]	= (int32_t)(g * 32768.0f);
        }
        // The two white passthrough terms need the same PSD compensation the
        // poles get above, gain sqrt(fs) keeps the flat tail level fixed.
        float ws = sqrtf((float)sampleRate);
        s->_pnW0q15 = (int32_t)(118.349472f * ws);
        s->_pnW1q15 = (int32_t)(25.583797f * ws);
    }

    s->_noiseSeed = 0x12345;

    s->_noiseAmp      = 0.0f;
    s->_breathGain    = 0.0f;
    s->_breathCycle   = 0;
    s->_nasalPoleFreq = 0;
    s->_f4cFreq = s->_f4cBW = 0;
    s->_f5cFreq = s->_f5cBW = 0;
    s->_f4pFreq = s->_f4pBW = 0;
    s->_f5pFreq = s->_f5pBW = 0;
    s->_f6pFreq = s->_f6pBW = 0;

}

//  SetVoice

void Synthesizer_SetVoice(SynthesizerState* s, int16_t nGain, bool bit16,
                  int16_t f4_Freq, int16_t f4_BW,
                  int16_t f5_Freq, int16_t f5_BW,
                  int16_t f4p_Freq, int16_t bw4p_BW,
                  int16_t f5p_Freq, int16_t bw5p_BW,
                  int16_t f6p_Freq, int16_t bw6p_BW,
                  int16_t aGain, int16_t aCycle) {
    s->_breathGain  = (aGain * Synthesizer_kNoiseGain) / 100.0f;
    s->_breathCycle = aCycle;

    s->_noiseAmp = nGain / 100.0f;
    if(bit16) s->_noiseAmp *= (0xCCCC / 65536.0f);

    s->_f4cFreq = Frame_HzToPitch(f4_Freq);
    s->_f4cBW	 = f4_BW;
    s->_f5cFreq = Frame_HzToPitch(f5_Freq);
    s->_f5cBW	 = f5_BW;
    // Fixed cascade F6: Klatt 1980 higher-pole correction (4900Hz, BW 1000, NFC=6).
    s->_f6cFreq = Frame_HzToPitch(4900);
    s->_f6cBW	 = 1000;
    // Fixed cascade F7/F8: Rabiner 1968 high poles the classic 10kHz Klatt got
    // free from phantom near-Nyquist poles, absent at 48kHz. Refills the >F6
    // voiced envelope so vowels do not cliff above 5kHz. Nyquist-clamped below.
    s->_f7cFreq       = Frame_HzToPitch(6500);
    s->_f7cBW	       = 720;
    s->_f8cFreq       = Frame_HzToPitch(7500);
    s->_f8cBW	       = 1250;
    s->_f4pFreq       = Frame_HzToPitch(f4p_Freq);
    s->_f4pBW	       = bw4p_BW;
    s->_f5pFreq       = Frame_HzToPitch(f5p_Freq);
    s->_f5pBW	       = bw5p_BW;
    s->_f6pFreq       = Frame_HzToPitch(f6p_Freq);
    s->_f6pBW	       = bw6p_BW;
    s->_nasalPoleFreq = Frame_HzToPitch(kNasalPoleHz);

    // No _noiseScale here: the pink generator's pole and tail gains already
    // hold its PSD rate-invariant, so scaling again overshot at high rates.
    s->_noiseGain_q0 = (int32_t)(128.0f * s->_noiseAmp * Synthesizer_kFricationGain);

    Synthesizer_InitFixedFormants(s);
}

// White-noise RMS gain of the DC-normalized two-pole resonator, applying
// the same near-Nyquist clamp as Calc_Pole_Coefficients. Ratio against the
// analog limit hz*sqrt(pi/bw) holds a branch's loudness rate-invariant.
static float Synthesizer_ResonatorNoiseGain(float hz, float bw, float fs) {
    float nyq = fs * 0.5f;
    if(hz >= nyq * 0.85f) {
        hz = nyq * 0.80f;
        bw = fmaxf(bw, 2000.0f);
    }
    float r	 = expf(-(float)M_PI * bw / fs);
    float w0 = 2.0f * (float)M_PI * hz / fs;
    float B = 2.0f * r * cosf(w0), C = -r * r, A = 1.0f - B - C;
    // Closed form for sum h[n]^2 of 1/(1 - B/z - C/z^2), times fs to turn
    // the normalized-frequency integral into Hz (input PSD is flat in Hz).
    return A * sqrtf(fs * (1.0f - C) / ((1.0f + C) * ((1.0f - C) * (1.0f - C) - B * B)));
}

static void Synthesizer_InitFixedFormants(SynthesizerState* s) {
    // Hump 2050 Hz wide 1000, low cut 1400 Hz
    float fs = (float)s->_sampleRate, r = expf(-(float)M_PI * 1000.0f / fs);
    s->_hissA	    = (int32_t)((1.0f - r * r) * 0.5f * 32768.0f);
    s->_hissB	    = (int32_t)(2.0f * r * cosf(2.0f * (float)M_PI * 2050.0f / fs) * 32768.0f);
    s->_hissC	    = (int32_t)(-r * r * 32768.0f);
    s->_hissCut_q15 = (int32_t)((1.0f - expf(-2.0f * (float)M_PI * 1400.0f / fs)) * 32768.0f);
    float A, B, C;

    Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f4b0, &s->_f4b1, &s->_f4B, &s->_f4C, s->_f4cFreq, s->_f4cBW, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f5cb0, &s->_f5cb1, &s->_f5cB, &s->_f5cC, s->_f5cFreq, s->_f5cBW, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f6cb0, &s->_f6cb1, &s->_f6cB, &s->_f6cC, s->_f6cFreq, s->_f6cBW, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f7cb0, &s->_f7cb1, &s->_f7cB, &s->_f7cC, s->_f7cFreq, s->_f7cBW, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f8cb0, &s->_f8cb1, &s->_f8cB, &s->_f8cC, s->_f8cFreq, s->_f8cBW, 50);

    // No amplitude fade near Nyquist: Calc_Pole_Coefficients clamps such
    // poles to 0.8*nyq with widened BW (S was fully silent at 8 kHz), and
    // peak normalization keeps each branch's loudness rate-invariant.

    Synthesizer_Calc_Pole_Coefficients(s, &A, &B, &C, s->_f4pFreq, s->_f4pBW, 50);
    A *= (Synthesizer_kNoiseGain / 8192.0f) * Synthesizer_NoiseComp(s, s->_f4pFreq, s->_f4pBW, 0.70f);
    Synthesizer_ToQ15(A, B, C, &s->_f4pA, &s->_f4pB, &s->_f4pC);

    Synthesizer_Calc_Pole_Coefficients(s, &A, &B, &C, s->_f5pFreq, s->_f5pBW, 50);
    A *= (Synthesizer_kNoiseGain / 8192.0f) * Synthesizer_NoiseComp(s, s->_f5pFreq, s->_f5pBW, 0.95f);
    Synthesizer_ToQ15(A, B, C, &s->_f5pA, &s->_f5pB, &s->_f5pC);

    Synthesizer_Calc_Pole_Coefficients(s, &A, &B, &C, s->_f6pFreq, s->_f6pBW, 50);
    A *= (Synthesizer_kNoiseGain / 8192.0f) * Synthesizer_NoiseComp(s, s->_f6pFreq, s->_f6pBW, 2.85f);
    Synthesizer_ToQ15(A, B, C, &s->_f6pA, &s->_f6pB, &s->_f6pC);

    Synthesizer_Calc_Pole_Coefficients(s, &A, &B, &C, s->_nasalPoleFreq, Synthesizer_kNasalBW, 50);
    Synthesizer_ToQ15(A, B, C, &s->_npA, &s->_npB, &s->_npC);
}

void Synthesizer_ComputeGlotWave(SynthesizerState* s, int16_t vGain) {
    s->_voiceGain_f = (vGain > 0) ? (vGain * 1140.0f) : 0.0f;
}

//  AdjFormant / NextNoise
static int16_t Synthesizer_AdjFormant(const SynthesizerState* s, int16_t pitch, int32_t formant) {
    if(s->LarynxOffset == 0 && s->PharyngealAmt == 0 && s->LipRounding == 0) return pitch;
    int32_t hz = Frame_PitchToHz(pitch) + s->LarynxOffset;
    hz += formant == 1   ? s->PharyngealAmt - (s->LipRounding / 2)
          : formant == 2 ? -s->PharyngealAmt * 2 - (s->LipRounding * 3)
          : formant == 3 ? -s->LipRounding
                 : 0;
    hz = MaxI(hz, (int32_t)50);
    hz = MinI(hz, (int32_t)8000);
    return Frame_HzToPitch((int16_t)hz);
}

static uint32_t Synthesizer_HissPlaceOf(int32_t phon) {
    uint32_t f = Tables_GetFeatureFlags(phon);
    return (f & kFric) != 0 && (f & kVoicedF) == 0 ? f & (kLabialF | kDentalF) : 0;
}

// Bypass noise fades reach into the neighbours, so the place holds through both of them
static void Synthesizer_SetHissPlace(SynthesizerState* s, const Frame* f, int32_t abAmp) {
    uint32_t place = Synthesizer_HissPlaceOf(f->Phon);
    bool rising    = abAmp > s->_hissAmp;
    s->_hissAmp    = abAmp;
    if(place == 0 && (Tables_GetFeatureFlags(f->Phon) & (kFric | kPlosiveF | kAffricateF)) == 0) {
        if(rising) place = Synthesizer_HissPlaceOf(f->NextPhon);
        if(place == 0 && abAmp > 0) place = s->_hissPlace;
    }
    if(place != s->_hissPlace) s->_hissD1 = s->_hissD2 = s->_hissX1 = s->_hissX2 = 0;
    s->_hissPlace = place;
}

// Lips leave a broad low hump over weak flat noise, a tongue at the teeth only loses its lows
static inline int32_t Synthesizer_ShapeHiss(SynthesizerState* s, int32_t x) {
    if((s->_hissPlace & kDentalF) != 0) {
        s->_hissD1 += (int32_t)(((int64_t)s->_hissCut_q15 * (x * 64 - s->_hissD1)) >> 15);
        return x - (s->_hissD1 >> 6);
    }
    int32_t in = (int32_t)(((int64_t)s->_hissA * (x - s->_hissX2)) >> 9);
    s->_hissX2 = s->_hissX1;
    s->_hissX1 = x;
    return (Synthesizer_fp_iir(32768, s->_hissB, s->_hissC, in, &s->_hissD1, &s->_hissD2) + x * 10) >> 6;
}

static int32_t Synthesizer_NextNoise(SynthesizerState* s) {
    // unsigned multiply wraps without overflow UB, the mask keeps the result in int32_t range
    s->_noiseSeed = (int32_t)(((uint32_t)s->_noiseSeed * 1103515245u + 12345u) & 0x7FFFFFFFu);
    return (s->_noiseSeed >> 16) & 0xFF;
}

//  Pink noise (Q15)
// State variables are Q15.  White input (Synthesizer_NextNoise(s)-128)<<8  32768 (Q15).
// Poles and gains are rate-adapted at construction; _pnP*q15/_pnG*q15 are Q15.

static int32_t Synthesizer_NextPinkNoise_q15(SynthesizerState* s) {
    int32_t w = (Synthesizer_NextNoise(s) - 128) * 256; // Q15 white noise

    s->_pink0	    = (int32_t)(((int64_t)s->_pnP0q15 * s->_pink0 + (int64_t)s->_pnG0q15 * w) >> 15);
    s->_pink1	    = (int32_t)(((int64_t)s->_pnP1q15 * s->_pink1 + (int64_t)s->_pnG1q15 * w) >> 15);
    s->_pink2	    = (int32_t)(((int64_t)s->_pnP2q15 * s->_pink2 + (int64_t)s->_pnG2q15 * w) >> 15);
    s->_pink3	    = (int32_t)(((int64_t)s->_pnP3q15 * s->_pink3 + (int64_t)s->_pnG3q15 * w) >> 15);
    s->_pink4	    = (int32_t)(((int64_t)s->_pnP4q15 * s->_pink4 + (int64_t)s->_pnG4q15 * w) >> 15);
    s->_pink5	    = (int32_t)((-(int64_t)s->_pnP5mq15 * s->_pink5 - (int64_t)s->_pnG5q15 * w) >> 15);
    int32_t sum = s->_pink0 + s->_pink1 + s->_pink2 + s->_pink3 + s->_pink4 + s->_pink5 + s->_pink6 + (int32_t)(((int64_t)s->_pnW0q15 * w) >> 15);
    s->_pink6	    = (int32_t)(((int64_t)s->_pnW1q15 * w) >> 15);

    return (int32_t)(((int64_t)5898 * sum) >> 15);
}

//  Calc_Pole / Calc_Zero Coefficients
// Identical to float version  output is float A/B/C, converted to Q15 by callers.

void Synthesizer_Calc_Pole_Coefficients(const SynthesizerState* s, float* Acoeff, float* Bcoeff, float* Ccoeff,
                        int16_t pitch, int16_t bandWidth,
                        int32_t voiceMinBW) {
    if(bandWidth > Synthesizer_kMaxBandWidth) bandWidth = (int16_t)Synthesizer_kMaxBandWidth;
    if(bandWidth < voiceMinBW) bandWidth = (int16_t)voiceMinBW;
    if(pitch < 256) pitch = 256;

    float hz      = (float)Frame_PitchToHz(pitch);
    float nyquist = s->_internalRate * 0.5f;
    if(hz >= nyquist * 0.85f) {
        hz	  = nyquist * 0.80f;
        bandWidth = (int16_t)MaxI(bandWidth, 2000);
    }
    float r = expf(-(float)M_PI * bandWidth / s->_internalRate);
    float w = 2.0f * (float)M_PI * hz / s->_internalRate;
    *Ccoeff	= -(r * r);
    *Bcoeff	= 2.0f * r * cosf(w);
    *Acoeff	= 1.0f - *Bcoeff - *Ccoeff;
}

// Matched one-zero resonator (Vicanek 2016, "Matched Second Order Digital
// Filters", sec 4.1): same impulse-invariant poles as Calc_Pole_Coefficients,
// but numerator b0+b1*z^-1 fitted so |H| matches the analog resonance
// prototype H(s)=w0^2/(w0^2+s*w0/Q+s^2) with f0=sqrt(F^2+(BW/2)^2), Q=f0/BW.
void Synthesizer_Calc_Matched_Pole_Coefficients(const SynthesizerState* s, float* b0, float* b1,
                            float* Bcoeff, float* Ccoeff,
                            int16_t pitch, int16_t bandWidth,
                            int32_t voiceMinBW) {
    if(bandWidth > Synthesizer_kMaxBandWidth) bandWidth = (int16_t)Synthesizer_kMaxBandWidth;
    if(bandWidth < voiceMinBW) bandWidth = (int16_t)voiceMinBW;
    if(pitch < 256) pitch = 256;

    double hz      = (double)Frame_PitchToHz(pitch);
    double nyquist = s->_internalRate * 0.5;
    if(hz >= nyquist * 0.85) {
        hz	  = nyquist * 0.80;
        bandWidth = (int16_t)MaxI(bandWidth, 2000);
    }
    double bw = bandWidth, fs = s->_internalRate;
    // Poles: identical values to Calc_Pole_Coefficients (Klatt sign convention).
    double a1 = -2.0 * exp(-M_PI * bw / fs) * cos(2.0 * M_PI * hz / fs);
    double a2 = exp(-2.0 * M_PI * bw / fs);
    *Bcoeff	  = (float)(-a1);
    *Ccoeff	  = (float)(-a2);

    double f0 = sqrt(hz * hz + 0.25 * bw * bw);
    double Q  = f0 / bw;
    double w0 = 2.0 * M_PI * f0 / fs;
    // Vicanek eq. 26-27, 31-34. Double precision required for the B1 cancellation.
    double p1 = sin(0.5 * w0);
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
        *b0 = (float)sB0;
        *b1 = 0.0f;
        return;
    }
    *b0 = (float)(0.5 * (sB0 + sqrt(B1)));
    *b1 = (float)(sB0 - *b0);
}

void Synthesizer_Calc_Zero_Coefficients(const SynthesizerState* s, float* Acoeff, float* Bcoeff, float* Ccoeff,
                        int16_t pitch, int16_t bandWidth) {
    if(bandWidth > Synthesizer_kMaxBandWidth) bandWidth = (int16_t)Synthesizer_kMaxBandWidth;
    if(pitch < 256) pitch = 256;

    float hz = (float)Frame_PitchToHz(pitch);
    float r	 = expf(-(float)M_PI * bandWidth / s->_internalRate);
    float w	 = 2.0f * (float)M_PI * hz / s->_internalRate;
    *Ccoeff	 = r * r;
    *Bcoeff	 = -2.0f * r * cosf(w);
    *Acoeff	 = 1.0f + *Bcoeff + *Ccoeff;
}

//  SynthesizeFrame

void Synthesizer_SynthesizeFrame(SynthesizerState* s, Frame frame, int16_t* outputBuffer, int32_t offset) {

    //  Frame-boundary target amplitudes (Q8 = float * 256)
    // Level rises 8.7 dB per doubling of pressure above phonation threshold (Titze and Sundberg 1992).
    // Threshold Pth = 0.14 + 0.06 (F0/F0mean)^2 kPa is 0.2 at speaking pitch against 0.96 kPa phrase-initial
    // lung pressure, and excess is taken over the threshold at the current pitch.
    s->_psDrive	  = frame.Drive / 100.0f;
    float pthR	  = frame.F0 > 0 && s->BasePitchHz > 0 ? (float)Frame_PitchToHz(frame.F0) / (float)s->BasePitchHz : 1.0f;
    float pth	  = 0.14f + 0.06f * pthR * pthR;
    float excess	  = fmaxf(0.0f, (0.96f * s->_psDrive / pth - 1.0f) / 3.8f);
    float levelExcess = excess;
    // Effort scales pressure above threshold, 50 conversational and 0 unset. Loud adds 10 dB,
    // soft takes 4.5 dB off (Holmberg et al. 1988, Traunmuller and Eriksson 2000). Listeners judge
    // effort by spectrum and F0 more than level, so output level takes a third of it for headroom.
    if(frame.Effort != 0) {
        float e = frame.Effort / 50.0f - 1.0f;
        float m	 = exp2f((e > 0.0f ? 7.6f : 3.6f) * e / 8.7f);
        excess *= m;
        levelExcess *= powf(m, 0.35f);
        s->_psDrive = pth * (1.0f + 3.8f * excess) / 0.96f;
    }
    // Faster closure at higher pressure lifts partials above 2 F0 against the fundamental. Shelf gain is 3x
    // the target since a third of it reaches the 1-5 kHz balance, 0.33 dB per dB of level, 0.44 for high
    // voices (Sundberg and Nordenberg 2006). Level is compensated so the shelf only redistributes energy.
    float emphK	  = 1.0f + 0.33f * fmaxf(0.0f, fminf(1.0f, (s->BasePitchHz - 110.0f) / 110.0f));
    float emphDb	  = fmaxf(-12.0f, fminf(12.0f, emphK * 29.0f * log10f(fmaxf(excess, 0.01f))));
    float dEmphG	  = (powf(10.0f, emphDb / 20.0f) - s->_emphG) / s->SampFrameLen;
    float dEmphComp	  = (powf(10.0f, -0.7f * emphDb / 20.0f) - s->_emphComp) / s->SampFrameLen;
    float emphHz	  = frame.F0 > 0 ? fmaxf(150.0f, fminf(600.0f, 2.0f * (float)Frame_PitchToHz(frame.F0))) : 300.0f;
    float emphA	  = 1.0f - expf(-2.0f * (float)M_PI * emphHz / (float)s->_sampleRate);
    int32_t tVoiceAmp = (int32_t)(frame.Av * s->_speechVolume * 256.0f * powf(levelExcess, 1.45f));
    int32_t tFricAmp  = (int32_t)(frame.Af * s->_speechVolume * 4.0f * 256.0f);
    int32_t tAbAmp	  = (int32_t)(frame.AB * s->_speechVolume * 256.0f);
    Synthesizer_SetHissPlace(s, &frame, tAbAmp);
    int32_t tPAmp2	  = (int32_t)(frame.A2 / 32.0f * 256.0f);
    int32_t tPAmp3	  = (int32_t)(frame.A3 / 32.0f * 256.0f);
    int32_t tPAmp4	  = (int32_t)(frame.A4 / 32.0f * 256.0f);
    int32_t tPAmp5	  = (int32_t)(frame.A5 / 32.0f * 256.0f);
    int32_t tPAmp6	  = (int32_t)(frame.A6 / 32.0f * 256.0f);

    //  Onset reset (voiced/fricated start from silence)
    if(s->_voiceAmp_q8 == 0 && s->_fricAmp_q8 == 0 && (tVoiceAmp > 0 || tFricAmp > 0)) {
        s->_glotPhase	 = 0;
        s->_shimmerScale	 = 1.0f;
        s->_diploScale	 = 1.0f;
        s->_cycleCount	 = 0;
        s->_fryStallSamples = 0;
        s->_diploPhase	 = 0;
        s->_sgD1 = s->_sgD2 = 0;
        s->_f1D1 = s->_f1D2 = s->_f2D1 = s->_f2D2 = s->_f3D1 = s->_f3D2 = s->_f4D1 = s->_f4D2 = s->_f5cD1 = s->_f5cD2 = s->_f6cD1 = s->_f6cD2 = 0;
        s->_f7cD1 = s->_f7cD2 = s->_f8cD1 = s->_f8cD2 = 0;
        s->_f1X1 = s->_f2X1 = s->_f3X1 = s->_f4X1 = s->_f5cX1 = s->_f6cX1 = s->_f7cX1 = s->_f8cX1 = 0.0f;
        s->_npD1 = s->_npD2 = s->_nzD1 = s->_nzD2 = 0;
        s->_preemphPrev		      = 0;
        s->_tiltPrev		      = 0;

        float A, B, C;
        Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f1b0, &s->_f1b1, &B, &C, Synthesizer_AdjFormant(s, (int16_t)(frame.F1 + s->_f1FreqOffset), 1), frame.Bw1, 50);
        s->_f1r	= sqrtf(-C);
        s->_f1cosw = (s->_f1r > 0.0f) ? B / (2.0f * s->_f1r) : 1.0f;
        Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f2b0, &s->_f2b1, &B, &C, Synthesizer_AdjFormant(s, (int16_t)(frame.F2 + s->_f2FreqOffset), 2), frame.Bw2, 50);
        s->_f2r	= sqrtf(-C);
        s->_f2cosw = (s->_f2r > 0.0f) ? B / (2.0f * s->_f2r) : 1.0f;
        s->_f2B	= (int32_t)(2.0f * s->_f2r * s->_f2cosw * 32768.0f);
        s->_f2C	= -(int32_t)(s->_f2r * s->_f2r * 32768.0f);
        s->_f2A	= 32768 - s->_f2B - s->_f2C;
        Synthesizer_Calc_Matched_Pole_Coefficients(s, &s->_f3b0, &s->_f3b1, &B, &C, Synthesizer_AdjFormant(s, (int16_t)(frame.F3 + s->_f3FreqOffset), 3), frame.Bw3, 50);
        s->_f3r	= sqrtf(-C);
        s->_f3cosw = (s->_f3r > 0.0f) ? B / (2.0f * s->_f3r) : 1.0f;
        s->_f3B	= (int32_t)(2.0f * s->_f3r * s->_f3cosw * 32768.0f);
        s->_f3C	= -(int32_t)(s->_f3r * s->_f3r * 32768.0f);
        s->_f3A	= 32768 - s->_f3B - s->_f3C;

        if(frame.FNZ != s->_nasalPoleFreq) {
            Synthesizer_Calc_Zero_Coefficients(s, &A, &B, &C, frame.FNZ, Synthesizer_kNasalBW);
            s->_nasalNorm_q15 = (A != 0.0f)
                         ? (int32_t)((s->_npA / 32768.0f) / A * 32768.0f)
                         : 32768;
            Synthesizer_ToQ15(A, B, C, &s->_nzA, &s->_nzB, &s->_nzC);
        } else {
            s->_nzA	       = s->_npA;
            s->_nzB	       = -s->_npB;
            s->_nzC	       = -s->_npC;
            s->_nasalNorm_q15 = 32768;
        }

        s->_voiceAmp_q8 = 0;
        s->_fricAmp_q8  = 0;
        s->_abAmp_q8    = 0;
        s->_pAmp2_q8    = tPAmp2;
        s->_pAmp3_q8    = tPAmp3;
        s->_pAmp4_q8    = tPAmp4;
        s->_pAmp5_q8    = tPAmp5;
        s->_pAmp6_q8    = tPAmp6;
    }

    //  Target (r, cos) and matched numerator for variable cascade formants
    float f1T_b0, f1T_b1, f1TB, f1TC, f2T_b0, f2T_b1, f2TB, f2TC, f3T_b0, f3T_b1, f3TB, f3TC;
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &f1T_b0, &f1T_b1, &f1TB, &f1TC, Synthesizer_AdjFormant(s, (int16_t)(frame.F1 + s->_f1FreqOffset), 1), frame.Bw1, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &f2T_b0, &f2T_b1, &f2TB, &f2TC, Synthesizer_AdjFormant(s, (int16_t)(frame.F2 + s->_f2FreqOffset), 2), frame.Bw2, 50);
    Synthesizer_Calc_Matched_Pole_Coefficients(s, &f3T_b0, &f3T_b1, &f3TB, &f3TC, Synthesizer_AdjFormant(s, (int16_t)(frame.F3 + s->_f3FreqOffset), 3), frame.Bw3, 50);

    float f1T_r = sqrtf(-f1TC), f1T_cw = f1T_r > 0.0f ? f1TB / (2.0f * f1T_r) : 1.0f;
    float f2T_r = sqrtf(-f2TC), f2T_cw = f2T_r > 0.0f ? f2TB / (2.0f * f2T_r) : 1.0f;
    float f3T_r = sqrtf(-f3TC), f3T_cw = f3T_r > 0.0f ? f3TB / (2.0f * f3T_r) : 1.0f;

    int32_t nzTA_q, nzTB_q, nzTC_q, tNasalNorm_q15 = 32768;
    if(frame.FNZ != s->_nasalPoleFreq) {
        float A, B, C;
        Synthesizer_Calc_Zero_Coefficients(s, &A, &B, &C, frame.FNZ, Synthesizer_kNasalBW);
        tNasalNorm_q15 = (A != 0.0f)
                     ? (int32_t)((s->_npA / 32768.0f) / A * 32768.0f)
                     : 32768;
        Synthesizer_ToQ15(A, B, C, &nzTA_q, &nzTB_q, &nzTC_q);
    } else {
        nzTA_q = s->_npA;
        nzTB_q = -s->_npB;
        nzTC_q = -s->_npC;
    }

    const int8_t(*idProf)[kProfN] = IdentityProfiles_Get(s->IdentityProfile);
    const int8_t* idCap	    = IdentityProfiles_GetCap(s->IdentityProfile);
    const IdentityProfiles_Predictor* idPred = IdentityProfiles_GetPredictor(s->IdentityProfile);
    const bool identity = idProf || idPred;
    if(identity) {
        float	 a    = expf(-(float)s->BaseFrameLen / (s->_sampleRate * 0.04f));
        uint16_t bits = (frame.Phon >= 0 && frame.Phon < IdentityProfiles_kNumPhonFeatures) ? IdentityProfiles_kPhonFeatures[frame.Phon] : 0;
        for(int k = 0; k < IdentityProfiles_kNumFeatures; ++k) s->_idFeat[k] = a * s->_idFeat[k] + (1.0f - a) * (float)((bits >> k) & 1);

        // Fant higher-pole correction for neutral tract modes (2n-1)*500 Hz above F8, plus open-phase noise high-pass at 3 kHz
        if(s->_idHpcRate != s->_sampleRate || s->_idTract != s->TractScale) {
            s->_idHpcRate = s->_sampleRate;
            s->_idTract   = s->TractScale;
            s->_pfRate    = 0;
            // constant bin spacing and pole density in Hz, so the fit resolves the same detail at any rate
            double span = 0.5 * s->_sampleRate / IdentityProfiles_kMaxHz;
            s->_idN	    = MaxI(2, (int)lround((kProfS - 1) * span) + 1);
            s->_idP	    = MaxI(2, (int)lround(IdentityProfiles_kLpcOrder * span));
            Synthesizer_Assign(&s->_idTrig, (size_t)(2 * s->_idN));
            Synthesizer_Assign(&s->_idCorr, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idWarp, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idAdd, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idPower, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idHpc, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idFixPower, (size_t)(s->_idN));
            Synthesizer_Assign(&s->_idWork, (size_t)(4 * (s->_idP + 1)));
            Synthesizer_Assign(&s->_lpcK, (size_t)(s->_idP + 1));
            Synthesizer_Assign(&s->_lpcSt, (size_t)(s->_idP + 1));
            Synthesizer_Assign(&s->_lpcDk, (size_t)(s->_idP + 1));
            for(int j = 0; j < s->_idN; ++j) {
                double w = M_PI * j / (s->_idN - 1), h = sin(0.5 * w);
                s->_idTrig[j]            = (float)cos(w);
                s->_idTrig[s->_idN + j] = (float)(2.0 * h * h);
                double v = fmin(M_PI, M_PI * j / (s->_idN - 1) * s->_sampleRate / (2.0 * IdentityProfiles_kMaxHz));
                s->_idWarp[j] = (float)cos(v + 2.0 * atan2(IdentityProfiles_kWarp * sin(v), 1.0 - IdentityProfiles_kWarp * cos(v)));
            }
            s->_idFixInit = false;
            for(int j = 0; j < s->_idN; ++j) {
                double f = 0.5 * s->_sampleRate * j / (s->_idN - 1), acc = 0.0;
                for(int n = 9; n < 49; ++n) {
                    double fn = (2 * n - 1) * 500.0 * s->TractScale, re = 1.0 - (f / fn) * (f / fn), im = 0.15 * f / fn;
                    acc -= 10.0 * log10(re * re + im * im);
                }
                s->_idHpc[j] = (float)acc;
            }
            double w = 2.0 * M_PI * 3000.0 / s->_sampleRate, c = cos(w), al = sin(w) / (2.0 * 0.7071), a0 = 1.0 + al;
            s->_idNoiseB[0] = (float)((1.0 + c) / 2.0 / a0);
            s->_idNoiseB[1] = (float)(-(1.0 + c) / a0);
            s->_idNoiseB[2] = s->_idNoiseB[0];
            s->_idNoiseB[3] = (float)(-2.0 * c / a0);
            s->_idNoiseB[4] = (float)((1.0 - al) / a0);
        }

        // Nasal pole and zero stay outside the fit (all-pole cannot make the zero), they filter the lattice input instead

        // Solved every second frame, coefficients ramp to each target over two frames
        if((s->_idSolveCount++ & 1) == 0) {
            float* corr = s->_idCorr;
            const int n = s->_idN;
            for(int j = 0; j < n; ++j) corr[j] = 0.0f;
            // unvoiced frames take no table and no higher-pole correction to offset it
            if(frame.Av > 0)
                for(int j = 0; j < n; ++j) corr[j] = s->_idHpc[j];
            if(idProf && frame.Av > 0) {
                float tab[kProfN];
                for(int i = 0; i < kProfN; i += kStep) tab[i] = idProf[IdentityProfiles_kNumFeatures][i];
                for(int k = 0; k < IdentityProfiles_kNumFeatures; ++k) {
                    float w = s->_idFeat[k];
                    if(w > 1e-4f)
                        for(int i = 0; i < kProfN; i += kStep) tab[i] += w * idProf[k][i];
                }
                for(int i = 0; i < kProfN; i += kStep) tab[i] = fminf(tab[i], (float)idCap[i]) * IdentityProfiles_kDbStep;
                // profile grid spans 0 to kMaxHz, engine grid spans 0 to Nyquist
                const float bins = 0.5f * s->_sampleRate / (n - 1) / IdentityProfiles_kMaxHz * (kProfS - 1);
                for(int j = 0; j < n; ++j) {
                    float x = bins * j;
                    int	  i = (int)x;
                    corr[j] += i >= kProfS - 1 ? 0.0f : tab[kStep * i] + (x - i) * (tab[kStep * (i + 1)] - tab[kStep * i]);
                }
            }

            const bool predict = idPred && frame.Av > 0;
            float	   keys[IdentityProfiles_kNumKeys];
            if(predict) {
                // octaves re typical F1 F2 F3
                const float formant[3] = {Synthesizer_AdjFormant(s, (int16_t)(frame.F1 + s->_f1FreqOffset), 1) / 256.0f - 4.32f,
                              Synthesizer_AdjFormant(s, (int16_t)(frame.F2 + s->_f2FreqOffset), 2) / 256.0f - 5.9f, frame.F3 / 256.0f - 6.64f};
                Frame toneFrame = frame;
                Synthesizer_TonePastFricative(&toneFrame);
                Synthesizer_PredictorKeys(&toneFrame, formant, keys);
                Synthesizer_AddPrediction(s, idPred, keys, corr);
            }

            const Synthesizer_LpcPower sec[3] = {Synthesizer_SectionPower(f1T_b0, f1T_b1, -f1TB, -f1TC), Synthesizer_SectionPower(f2T_b0, f2T_b1, -f2TB, -f2TC), Synthesizer_SectionPower(f3T_b0, f3T_b1, -f3TB, -f3TC)};
            // F4-F8 only change with voice or rate, recompute their response when coefficients move
            const float fixKey[20] = {s->_f4b0, s->_f4b1, s->_f4B, s->_f4C, s->_f5cb0, s->_f5cb1, s->_f5cB, s->_f5cC, s->_f6cb0, s->_f6cb1, s->_f6cB, s->_f6cC,
                          s->_f7cb0, s->_f7cb1, s->_f7cB, s->_f7cC, s->_f8cb0, s->_f8cb1, s->_f8cB, s->_f8cC};
            if(!s->_idFixInit || !Synthesizer_KeyEqual(fixKey, s->_idFixKey)) {
                memcpy(s->_idFixKey, fixKey, sizeof(s->_idFixKey));
                s->_idFixInit = true;
                for(int j = 0; j < n; ++j) s->_idFixPower[j] = 1.0f;
                for(int q = 0; q < 5; ++q) {
                    const float*		 k = fixKey + 4 * q;
                    const Synthesizer_LpcPower z = Synthesizer_SectionPower(k[0], k[1], -k[2], -k[3]);
                    for(int j = 0; j < n; ++j) s->_idFixPower[j] *= Synthesizer_PowerNum(&z, s->_idTrig[n + j]) / Synthesizer_PowerDen(&z, s->_idTrig[n + j]);
                }
            }
            if(predict) Synthesizer_AddTone(s, idPred, keys, sec, corr);
            float* kT = s->_idWork + 3 * (s->_idP + 1);
            for(int i = 0; i <= s->_idP; ++i) kT[i] = 0.0f;
            float  gT = 0.0f, gainLog = 0.0f;
            Synthesizer_SolveIdentityLpc(sec, 3, s->_idFixPower, corr, s->_idTrig, n, s->_idP, predict ? 2.0f * (float)M_PI * 60.0f / s->_sampleRate : 0.0f, s->_idPower, s->_idWork, kT, &gT, &gainLog);
            if(idPred) Synthesizer_SetLowBands(s, predict, gT);
            if(predict) {
                // prediction changes tone only, loudness stays what it was without it
                float with = 0.0f, without = 0.0f;
                for(int j = 0; j < n; ++j) {
                    with += s->_idPower[j];
                    without += s->_idPower[j] * expf(-s->_idAdd[j]);
                }
                const float keep = 0.5f * logf(fmaxf(without, 1e-30f) / fmaxf(with, 1e-30f));
                gT *= expf(keep);
                gainLog += keep;
            }
            // the profile shapes timbre, its long-term gain over the plain voice is removed over 1.5 s of voicing
            if(frame.Av > 0) {
                float ab     = expf(-2.0f * s->SampFrameLen / (s->_sampleRate * 1.5f));
                s->_idGainBias  = s->_idBiasInit ? ab * s->_idGainBias + (1.0f - ab) * gainLog : gainLog;
                s->_idBiasInit  = true;
            }
            gT *= expf(-s->_idGainBias);
            for(int i = 1; i <= s->_idP; ++i) s->_lpcDk[i] = (kT[i] - s->_lpcK[i]) / (2 * s->SampFrameLen);
            s->_lpcDg = (gT - s->_lpcG) / (2 * s->SampFrameLen);
            s->_idRampLen = s->SampFrameLen;
        }
    }

    //  Per-sample interpolation deltas
    int32_t dVoiceAmp = (tVoiceAmp - s->_voiceAmp_q8) / s->SampFrameLen;
    int32_t dFricAmp  = (tFricAmp - s->_fricAmp_q8) / s->SampFrameLen;
    int32_t dAbAmp	  = (tAbAmp - s->_abAmp_q8) / s->SampFrameLen;
    int32_t dPAmp2	  = (tPAmp2 - s->_pAmp2_q8) / s->SampFrameLen;
    int32_t dPAmp3	  = (tPAmp3 - s->_pAmp3_q8) / s->SampFrameLen;
    int32_t dPAmp4	  = (tPAmp4 - s->_pAmp4_q8) / s->SampFrameLen;
    int32_t dPAmp5	  = (tPAmp5 - s->_pAmp5_q8) / s->SampFrameLen;
    int32_t dPAmp6	  = (tPAmp6 - s->_pAmp6_q8) / s->SampFrameLen;

    float	df1r = (f1T_r - s->_f1r) / s->SampFrameLen, df1cw = (f1T_cw - s->_f1cosw) / s->SampFrameLen;
    float	df2r = (f2T_r - s->_f2r) / s->SampFrameLen, df2cw = (f2T_cw - s->_f2cosw) / s->SampFrameLen;
    float	df3r = (f3T_r - s->_f3r) / s->SampFrameLen, df3cw = (f3T_cw - s->_f3cosw) / s->SampFrameLen;
    float	df1b0 = (f1T_b0 - s->_f1b0) / s->SampFrameLen, df1b1 = (f1T_b1 - s->_f1b1) / s->SampFrameLen;
    float	df2b0 = (f2T_b0 - s->_f2b0) / s->SampFrameLen, df2b1 = (f2T_b1 - s->_f2b1) / s->SampFrameLen;
    float	df3b0 = (f3T_b0 - s->_f3b0) / s->SampFrameLen, df3b1 = (f3T_b1 - s->_f3b1) / s->SampFrameLen;
    int32_t dNzA = (nzTA_q - s->_nzA) / s->SampFrameLen, dNzB = (nzTB_q - s->_nzB) / s->SampFrameLen, dNzC = (nzTC_q - s->_nzC) / s->SampFrameLen;
    int32_t dNasalNorm = (tNasalNorm_q15 - s->_nasalNorm_q15) / s->SampFrameLen;

    // Modulation targets (Q8 for depth/rate; Q15 for tremDepth/asp/tilt).
    int32_t tVibDepth  = (int32_t)frame.VibDepth * 256;
    int32_t tVibRate   = (int32_t)(frame.VibRate / 10.0f * 256.0f);
    int32_t tTremDepth = (int32_t)(frame.TremDepth / 100.0f * 32768.0f);
    int32_t tTremRate  = (int32_t)(frame.TremRate / 10.0f * 256.0f);
    int32_t tAsp	   = (int32_t)(frame.Aspiration / 100.0f * 32768.0f);
    int32_t tTilt	   = (int32_t)(((frame.Tilt / 100.0f) * 1.745625f - 0.7915625f) * 32768.0f);

    int32_t dVibDepth  = (tVibDepth - s->_vibDepth_q8) / s->SampFrameLen;
    int32_t dVibRate   = (tVibRate - s->_vibRate_q8) / s->SampFrameLen;
    int32_t dTremDepth = (tTremDepth - s->_tremDepth_q15) / s->SampFrameLen;
    int32_t dTremRate  = (tTremRate - s->_tremRate_q8) / s->SampFrameLen;
    int32_t dAsp	   = (tAsp - s->_asp_q15) / s->SampFrameLen;
    int32_t dTilt	   = (tTilt - s->_tilt_q15) / s->SampFrameLen;

    // tilt values map to the source lowpass corner, fc = -Synthesizer_kTiltCornerScaleHz * ln(value),
    // converted per frame and interpolated per sample
    float tiltD  = Synthesizer_TiltPole(s, s->_tilt_q15);
    float dTiltD = (Synthesizer_TiltPole(s, tTilt) - tiltD) / s->SampFrameLen;

    // F0-dependent voicing gain compensation: cascade output climbs with F0,
    // so attenuate voiced excitation above a reference pitch to avoid clipping.
    float voiceF0Comp = 1.0f;
    {
        float	    f0Hz	 = (float)Frame_PitchToHz(frame.F0);
        const float kF0CompRef	 = 220.0f; // pitch at/below which gain is unchanged
        const float kF0CompExp	 = 0.85f;  // attenuation slope in log-pitch
        const float kF0CompFloor = 0.40f;  // strongest attenuation allowed
        if(f0Hz > kF0CompRef) {
            voiceF0Comp = powf(kF0CompRef / f0Hz, kF0CompExp);
            if(voiceF0Comp < kF0CompFloor) voiceF0Comp = kF0CompFloor;
        }
    }

    float closeK = 1.0f, glotW = Synthesizer_kGlotTilt;
    int32_t oqGrow = 0;
    {
        float f0Hz = (float)Frame_PitchToHz(frame.F0);
        if(frame.F0 > 0 && f0Hz > Synthesizer_kPulseRefHz) {
            float oct = log2f(f0Hz / Synthesizer_kPulseRefHz);
            closeK	  = fmaxf(0.25f, exp2f(-Synthesizer_kCloseShareRate * oct));
            glotW	  = fminf(0.5f, Synthesizer_kGlotTilt * exp2f(Synthesizer_kStepRate * oct));
            oqGrow	  = (int32_t)(Synthesizer_kOqRate * oct * 16777216.0f);
        }
    }

    float breathGainBase = s->_breathGain / 8192.0f;

    // breath high bank, retune to this frame's formants
    s->_breathBankN = 0;
    if(s->BreathAmt > 0) {
        const float fs	  = (float)s->_sampleRate;
        const float fz[5] = {(float)Frame_PitchToHz(Synthesizer_AdjFormant(s, (int16_t)(frame.F1 + s->_f1FreqOffset), 1)),
                     (float)Frame_PitchToHz(Synthesizer_AdjFormant(s, (int16_t)(frame.F2 + s->_f2FreqOffset), 2)),
                     (float)Frame_PitchToHz(Synthesizer_AdjFormant(s, (int16_t)(frame.F3 + s->_f3FreqOffset), 3)),
                     (float)Frame_PitchToHz(s->_f4cFreq), (float)Frame_PitchToHz(s->_f5cFreq)};
        const float bz[5] = {(float)frame.Bw1, (float)frame.Bw2, (float)frame.Bw3, (float)s->_f4cBW, (float)s->_f5cBW};
        float	    gain  = Synthesizer_kBreathHighGain;
        for(int k = 0; k < 5; ++k, gain *= Synthesizer_kBreathHighDecay) {
            float f = fz[k] + Synthesizer_kBreathHighShift;
            if(f >= 0.45f * fs) continue; // band would sit at/above Nyquist
            float	    bw = fmaxf(Synthesizer_kBreathHighBwMin, bz[k] * Synthesizer_kBreathHighBwMul);
            float	    w = 2.0f * (float)M_PI * f / fs, al = sinf(w) * bw / (2.0f * f), a0 = 1.0f + al;
            Synthesizer_BreathBand* h = &s->_breathBank[s->_breathBankN++];
            h->b0	      = al / a0;
            h->b2	      = -al / a0;
            h->a1	      = -2.0f * cosf(w) / a0;
            h->a2	      = (1.0f - al) / a0;
            h->gain	      = gain;
        }
    }

    // second frame of the filter ramp may be longer or shorter than the first
    if(identity && s->_idRampLen > 0 && s->_idRampLen != s->SampFrameLen) {
        const float r = (float)s->_idRampLen / s->SampFrameLen;
        for(int i = 1; i <= s->_idP; ++i) s->_lpcDk[i] *= r;
        for(int k = 0; k < 3; ++k) s->_lowDg[k] *= r;
        s->_lpcDg *= r;
        s->_idRampLen = s->SampFrameLen;
    }

    //  Per-sample loop
    for(int32_t sampCtr = s->SampFrameLen - 1; sampCtr >= 0; --sampCtr) {

        // Step all interpolated state.
        s->_voiceAmp_q8 += dVoiceAmp;
        s->_fricAmp_q8 += dFricAmp;
        s->_abAmp_q8 += dAbAmp;
        s->_pAmp2_q8 += dPAmp2;
        s->_pAmp3_q8 += dPAmp3;
        s->_pAmp4_q8 += dPAmp4;
        s->_pAmp5_q8 += dPAmp5;
        s->_pAmp6_q8 += dPAmp6;
        // Step F1-F3 in (r, cos) space  poles are always stable by construction.
        s->_f1r += df1r;
        s->_f1cosw += df1cw;
        s->_f2r += df2r;
        s->_f2cosw += df2cw;
        s->_f3r += df3r;
        s->_f3cosw += df3cw;
        // Step matched numerators; b0>|b1| region is convex so interpolants stay minimum-phase.
        s->_f1b0 += df1b0;
        s->_f1b1 += df1b1;
        s->_f2b0 += df2b0;
        s->_f2b1 += df2b1;
        s->_f3b0 += df3b0;
        s->_f3b1 += df3b1;
        // Derive float B/C for cascade; derive Q15 for F2/F3 parallel bank.
        float f1Bf = 2.0f * s->_f1r * s->_f1cosw, f1Cf = -s->_f1r * s->_f1r;
        float f2Bf = 2.0f * s->_f2r * s->_f2cosw, f2Cf = -s->_f2r * s->_f2r;
        float f3Bf = 2.0f * s->_f3r * s->_f3cosw, f3Cf = -s->_f3r * s->_f3r;
        s->_f2B = (int32_t)(f2Bf * 32768.0f);
        s->_f2C = (int32_t)(f2Cf * 32768.0f);
        s->_f2A = 32768 - s->_f2B - s->_f2C;
        s->_f3B = (int32_t)(f3Bf * 32768.0f);
        s->_f3C = (int32_t)(f3Cf * 32768.0f);
        s->_f3A = 32768 - s->_f3B - s->_f3C;
        s->_nzA += dNzA;
        s->_nzB += dNzB;
        s->_nzC += dNzC;
        s->_nasalNorm_q15 += dNasalNorm;
        s->_vibDepth_q8 += dVibDepth;
        s->_vibRate_q8 += dVibRate;
        s->_tremDepth_q15 += dTremDepth;
        s->_tremRate_q8 += dTremRate;
        s->_asp_q15 += dAsp;
        s->_tilt_q15 += dTilt;
        tiltD += dTiltD;
        s->_emphG += dEmphG;
        s->_emphComp += dEmphComp;

        // Vibrato: accumulate phase, look up sin.
        // Phase increment = vibRate_q8 * 512 / sampleRate
        //   (vibRate_q8 = Hz*256; 512 = (1<<17)/256; gives increment in [0, 1<<17))
        s->_vibratoPhase_fp += (uint32_t)(s->_vibRate_q8 * 512u / (uint32_t)s->_sampleRate);
        int32_t sinVib = Synthesizer_fp_sin(s->_vibratoPhase_fp); // Q15

        // glottal rate uses fractional Hz from the pitch code
        // ramped linearly from the previous frame so integer Hz held per frame does not staircase the F0
        if(sampCtr == s->SampFrameLen - 1) {
            s->_f0PrevHz  = s->_f0FrameHz;
            s->_f0FrameHz = frame.F0 > 0
                     ? 25.0f * (float)(1 << ((frame.F0 & 0xF00) >> 8)) * powf(2.0f, (frame.F0 & 0xFF) / 256.0f)
                     : 0.0f;
            // pressure below the one the pitch was planned at lowers it, above raises it
            float ref = fmaxf(0.05f, frame.DriveRef / 100.0f);
            s->_f0FrameHz *= 1.0f - 0.35f * (1.0f - s->_psDrive / ref);
        }
        float f0Hz = s->_f0FrameHz;
        if(s->_f0PrevHz > 0.0f && s->_f0FrameHz > 0.0f) {
            float t = (float)(s->SampFrameLen - sampCtr) / (float)s->SampFrameLen;
            f0Hz	= s->_f0PrevHz + (s->_f0FrameHz - s->_f0PrevHz) * t;
        }
        {
            int32_t fl = 0;
            for(int k = 0; k < 3; ++k) {
                s->_flutterPhase[k] += s->_flutterInc[k];
                fl += s_sin_lut[s->_flutterPhase[k] >> 23];
            }
            // sum of three unit sines has sd 1.2247, cents to ratio via ln2/1200
            f0Hz *= 1.0f + (float)fl * (Synthesizer_kFlutterCents / 1.2247f * 0.00057762f / 32768.0f);
        }
        f0Hz += (float)((int64_t)s->_vibDepth_q8 * sinVib) / 8388608.0f;
        if(f0Hz < 20.0f) f0Hz = 20.0f;
        s->_glotPhaseInc = (int32_t)(f0Hz * (float)(1 << 24) / (float)s->_sampleRate);

        // Tremolo: accumulate phase; compute tremMod Q15 = 1 - depth*(0.5+0.5*sin).
        s->_tremoloPhase_fp += (uint32_t)(s->_tremRate_q8 * 512u / (uint32_t)s->_sampleRate);
        int32_t sinTrem = Synthesizer_fp_sin(s->_tremoloPhase_fp); // Q15
        // 0.5 + 0.5*sin in Q15 = 16384 + sinTrem/2
        int32_t halfSin	    = 16384 + (sinTrem >> 1);
        int32_t tremMod_q15 = 32768 - (int32_t)(((int64_t)s->_tremDepth_q15 * halfSin) >> 15);

        // voiceAmpTrem Q8 = voiceAmp_q8 * tremMod_q15 >> 15
        int32_t voiceAmpTrem_q8 = (int32_t)(((int64_t)s->_voiceAmp_q8 * tremMod_q15) >> 15);

        float	cascadeInF = 0.0f, cascadeOutF = 0.0f;
        int32_t cascadeOut = 0;
        int32_t sampAB = 0, samp2 = 0, samp3 = 0, samp4 = 0, samp5 = 0, samp6 = 0;

        bool active = voiceAmpTrem_q8 > 0 || s->_fricAmp_q8 > 0 || s->_abAmp_q8 > 0 || s->_pAmp2_q8 > 0 || s->_pAmp3_q8 > 0 || s->_pAmp4_q8 > 0 || s->_pAmp5_q8 > 0 || s->_pAmp6_q8 > 0;
        // _asp_q15 excluded: aspGain is already gated by voiceAmpTrem_q8

        if(active) {
            if(voiceAmpTrem_q8 > 0) {
                // glotSample stays float: truncating it to int here quantized the
                // glottal pulse to ~voiceGain levels, so low VoicingGain produced a
                // coarse staircase = audible formant-colored noise. Matches float variant.
                float glotSample;

                if(s->_fryStallSamples > 0) s->_fryStallSamples--;
                int32_t prevPhase = s->_glotPhase;
                s->_glotPhase	  = (s->_fryStallSamples > 0 ? 0 : ((int32_t)(s->_glotPhaseInc * s->_instMul) + s->_glotPhase)) & 0xFFFFFF;

                if(s->_glotPhase < prevPhase) { // glottal cycle boundary
                    s->_shimmerScale = 1.0f;
                    if(s->Shimmer > 0) {
                        float sd      = s->Shimmer * 0.002f;
                        s->_shimmerScale = 1.0f + ((Synthesizer_NextNoise(s) - 128) / 128.0f) * sd;
                    }
                    // Folds go irregular as drive nears phonation threshold, 0.14 + 0.06 (F0/F0 speaking)^2 kPa (Titze 1992).
                    // Deviations correlate negatively cycle to cycle (Schoentgen 1995), so weak voice alternates into creak.
                    {
                        float f0Now = s->_glotPhaseInc * (float)s->_sampleRate / (float)(1 << 24);
                        s->_f0Ref	    = s->_f0Ref <= 0.0f ? f0Now : 0.995f * s->_f0Ref + 0.005f * f0Now;
                        float r	    = f0Now / fmaxf(1.0f, s->_f0Ref);
                        float ratio = (0.14f + 0.06f * r * r) / 0.96f / fmaxf(0.05f, s->_psDrive);
                        float st    = fmaxf(0.0f, fminf(1.0f, (ratio - 0.40f) / 0.35f));
                        float c	    = 0.3f + 0.4f * st;
                        float e1 = (Synthesizer_NextNoise(s) - 128) / 74.0f, e2 = (Synthesizer_NextNoise(s) - 128) / 74.0f;
                        s->_instT	 = fmaxf(-0.4f, fminf(0.4f, -c * s->_instT + 0.15f * st * e1));
                        s->_instA	 = fmaxf(-0.6f, fminf(0.6f, -c * s->_instA + 0.15f * st * e2));
                        s->_instMul = 1.0f / (1.0f + s->_instT);
                        s->_shimmerScale *= 1.0f + s->_instA;
                    }
                    if(s->Jitter > 0) {
                        int32_t jr = (int32_t)(s->Jitter * 0.0005f * (1 << 24));
                        s->_glotPhase = (s->_glotPhase + ((Synthesizer_NextNoise(s) - 128) * jr >> 7)) & 0xFFFFFF;
                    }
                    if(s->FryAmount > 0 && (Synthesizer_NextNoise(s) & 0xFF) < s->FryAmount) {
                        int32_t period	 = s->_glotPhaseInc > 0
                                       ? MinI((1 << 24) / s->_glotPhaseInc, (int32_t)1500)
                                       : (int32_t)200;
                        s->_fryStallSamples = (Synthesizer_NextNoise(s) * period) >> 8;
                        if(s->_fryStallSamples > 0) s->_glotPhase = 0;
                    }
                }

                float	fryFactor = (s->FryAmount > 0) ? fmaxf(0.05f, 1.0f - s->FryAmount * 0.003f) : 1.0f;
                int32_t effNe	  = MinI((int32_t)((Synthesizer_kOpenPhase + oqGrow) * fryFactor), (int32_t)15000000);

                int32_t phi = (int32_t)s->_glotPhase;
                glotSample  = Synthesizer_GlotPulseBL(phi, effNe, s->_glotPhaseInc, closeK, glotW) * s->_voiceGain_f;

                if(s->Diplophonia > 0) {
                    s->_diploPhase  = (s->_diploPhase + (s->_glotPhaseInc >> 1)) & 0xFFFFFF;
                    int32_t phiD = s->_diploPhase;
                    glotSample += Synthesizer_GlotPulseBL(phiD, effNe, s->_glotPhaseInc >> 1, closeK, glotW) * s->_voiceGain_f * (s->Diplophonia * 0.007f);
                }

                s->_emphLp += emphA * (glotSample - s->_emphLp);
                glotSample = (s->_emphLp + s->_emphG * (glotSample - s->_emphLp)) * s->_emphComp;

                float tiltedSample = (1.0f - tiltD) * glotSample + tiltD * s->_tiltPrev;
                s->_tiltPrev	   = tiltedSample;

                cascadeInF = tiltedSample * (float)voiceAmpTrem_q8 * (s->_shimmerScale / (256.0f * 8192.0f)) * voiceF0Comp;

                // Subglottal resonance (~350 Hz chest-cavity coupling).
                if(s->SubglottalAmt > 0) {
                    float sg = Synthesizer_fp_iir_f(s->_sgA, s->_sgB, s->_sgC, cascadeInF, &s->_sgD1, &s->_sgD2);
                    cascadeInF += sg * (s->SubglottalAmt * 0.005f);
                }

                // Cycle-synchronous breathiness.
                if(s->BreathAmt > 0) {
                    float openness = fmaxf(0.0f, glotSample);
                    float n	       = (float)(Synthesizer_NextNoise(s) - 128);
                    float tilted   = n - Synthesizer_kBreathTilt * s->_breathPrev;
                    s->_breathPrev    = n;
                    s->_breathExc     = tilted * openness * (voiceAmpTrem_q8 / 256.0f) * (s->BreathAmt * 0.00004f) * s->_noiseScale / 8192.0f;
                    cascadeInF += s->_breathExc;
                }

                if(identity) {
                    float y = (float)(Synthesizer_NextNoise(s) - 128);
                    for(int q = 0; q < 2; ++q) {
                        float o	       = s->_idNoiseB[0] * y + s->_idNoiseZ[q][0];
                        s->_idNoiseZ[q][0] = s->_idNoiseB[1] * y - s->_idNoiseB[3] * o + s->_idNoiseZ[q][1];
                        s->_idNoiseZ[q][1] = s->_idNoiseB[2] * y - s->_idNoiseB[4] * o;
                        y		= o;
                    }
                    cascadeInF += y * fmaxf(0.0f, glotSample) * (voiceAmpTrem_q8 / 256.0f) * 0.0002f * s->_noiseScale / 8192.0f;
                }
            } else {
                if(s->_breathGain > 0)
                    s->_glotPhase = (s->_glotPhaseInc + s->_glotPhase) & 0xFFFFFF;
                else
                    s->_glotPhase = 0;
                cascadeInF = 0.0f;
            }

            // Aspiration / breath gating.
            float breathGainNow = breathGainBase * (voiceAmpTrem_q8 / 256.0f);
            if(breathGainNow > 0.0f && (s->_glotPhase >> 16) > s->_breathCycle)
                cascadeInF += (float)(Synthesizer_NextNoise(s) - 128) * breathGainNow * s->_noiseScale / 2048.0f;

            if(s->_asp_q15 > 0) {
                float aspGain = (s->_asp_q15 / 32768.0f) * (voiceAmpTrem_q8 / 256.0f) * 0.5f;
                cascadeInF += (float)(Synthesizer_NextNoise(s) - 128) * aspGain * s->_noiseScale / 8192.0f;
            }

            float nasalOut = 0.0f;
            bool hasSound = voiceAmpTrem_q8 > 0 || s->_fricAmp_q8 > 0 || breathGainNow > 0.0f || s->_asp_q15 > 0;
            if(hasSound) {
                // Frication noise into cascade.
                cascadeInF += (float)(Synthesizer_NextNoise(s) - 128) * (s->_fricAmp_q8 / 256.0f) * s->_noiseScale / 8192.0f;

                // Nasal antiresonator (NZ): A=1 (same as float version; _nzA not applied here).
                cascadeOutF = cascadeInF + (s->_nzB / 32768.0f) * s->_nzD1 + (s->_nzC / 32768.0f) * s->_nzD2;
                s->_nzD2	    = s->_nzD1;
                s->_nzD1	    = cascadeInF;
                cascadeOutF *= (s->_nasalNorm_q15 / 32768.0f);

                // Nasal resonator (NP).
                cascadeOutF = Synthesizer_fp_iir_f(32768, s->_npB, s->_npC, cascadeOutF, &s->_npD1, &s->_npD2);
                nasalOut    = cascadeOutF;

                // Identity path replaces F1-F8 with its lattice below
                if(!identity) {
                    // Cascade F1F5: matched one-zero resonators (Vicanek 2016), all-float.
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f1b0, s->_f1b1, f1Bf, f1Cf, cascadeOutF, &s->_f1X1, &s->_f1D1, &s->_f1D2);
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f2b0, s->_f2b1, f2Bf, f2Cf, cascadeOutF, &s->_f2X1, &s->_f2D1, &s->_f2D2);
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f3b0, s->_f3b1, f3Bf, f3Cf, cascadeOutF, &s->_f3X1, &s->_f3D1, &s->_f3D2);
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f4b0, s->_f4b1, s->_f4B, s->_f4C, cascadeOutF, &s->_f4X1, &s->_f4D1, &s->_f4D2);
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f5cb0, s->_f5cb1, s->_f5cB, s->_f5cC, cascadeOutF, &s->_f5cX1, &s->_f5cD1, &s->_f5cD2);
                    // Fixed cascade F6 higher-pole correction (Klatt 1980, 4900Hz/BW1000).
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f6cb0, s->_f6cb1, s->_f6cB, s->_f6cC, cascadeOutF, &s->_f6cX1, &s->_f6cD1, &s->_f6cD2);
                    // F7/F8 refill the >5kHz voiced envelope (Rabiner 1968 high poles).
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f7cb0, s->_f7cb1, s->_f7cB, s->_f7cC, cascadeOutF, &s->_f7cX1, &s->_f7cD1, &s->_f7cD2);
                    cascadeOutF = Synthesizer_fp_iir_zff(s->_f8cb0, s->_f8cb1, s->_f8cB, s->_f8cC, cascadeOutF, &s->_f8cX1, &s->_f8cD1, &s->_f8cD2);
                }
            }
            // Q6 conversion: truncating to Q0 here left a ~36 LSB output step
            // (OutputGain*4) heard as broadband hiss behind voiced speech.
            // breath high bank, in parallel with the cascade.
            if(s->_breathBankN > 0) {
                float hb = 0.0f;
                for(int32_t k = 0; k < s->_breathBankN; ++k) {
                    Synthesizer_BreathBand* h = &s->_breathBank[k];
                    float	    y = h->b0 * s->_breathExc + h->z1;
                    h->z1	      = -h->a1 * y + h->z2;
                    h->z2	      = h->b2 * s->_breathExc - h->a2 * y;
                    hb += y * h->gain;
                }
                cascadeOutF += hb;
            }
            if(identity) {
                for(int i = 1; i <= s->_idP; ++i) s->_lpcK[i] += s->_lpcDk[i];
                s->_lpcG += s->_lpcDg;
                if(hasSound) {
                    float f = nasalOut * s->_lpcG;
                    for(int i = s->_idP; i >= 1; --i) {
                        f -= s->_lpcK[i] * s->_lpcSt[i - 1];
                        s->_lpcSt[i] = s->_lpcK[i] * f + s->_lpcSt[i - 1];
                    }
                    s->_lpcSt[0]   = f;
                    if(idPred) f = Synthesizer_LowBands(s, f);
                    cascadeOutF = f * IdentityProfiles_GetGain(s->IdentityProfile);
                    {
                        // Piriform fossae, one antiresonance per side at c/4D (Dang & Honda 1997), broad pole keeps DC gain at 1
                        if(s->_pfRate != s->_sampleRate) {
                            s->_pfRate = s->_sampleRate;
                            const float zbw = 450.0f;
                            const float depth[2] = {1.8f, 2.0f};
                            for(int k = 0; k < 2; ++k) {
                                float fz = 35000.0f * s->TractScale / (4.0f * depth[k]), w = 2.0f * (float)M_PI * fz / s->_sampleRate;
                                float rz = expf(-(float)M_PI * zbw / s->_sampleRate), rp = expf(-(float)M_PI * 1200.0f / s->_sampleRate);
                                s->_pfC[k][0] = -2.0f * rz * cosf(w); s->_pfC[k][1] = rz * rz;
                                s->_pfC[k][2] = -2.0f * rp * cosf(w); s->_pfC[k][3] = rp * rp;
                                s->_pfG[k] = (1.0f + s->_pfC[k][2] + s->_pfC[k][3]) / (1.0f + s->_pfC[k][0] + s->_pfC[k][1]);
                                s->_pfS[k][0] = s->_pfS[k][1] = 0.0f;
                            }
                        }
                        for(int k = 0; k < 2; ++k) {
                            float x = cascadeOutF * s->_pfG[k], y = x + s->_pfS[k][0];
                            s->_pfS[k][0] = s->_pfC[k][0] * x - s->_pfC[k][2] * y + s->_pfS[k][1];
                            s->_pfS[k][1] = s->_pfC[k][1] * x - s->_pfC[k][3] * y;
                            cascadeOutF = y;
                        }
                    }
                }
            }
            s->_breathExc = 0.0f;
            cascadeOut = (int32_t)(cascadeOutF * 64.0f);

            // Parallel bank noise. pink_fp / pink_float  32768 = 2^15 (from Q15 filter states),
            // so >>15 yields Q0 (float-scale), matching cascadeOut above.
            int32_t pink	      = Synthesizer_NextPinkNoise_q15(s);
            int32_t parallelNoise = (int32_t)(((int64_t)pink * s->_noiseGain_q0) >> 15);

            // Parallel bank amplitudes.
            // Target: A_float * pAmp_float * noise  (Q0 result)
            // A_q15 * pAmp_q8 * noise >> 23  =  (A_float*32768) * (pAmp_float*256) * noise / (32768*256)
            //                                 =  A_float * pAmp_float * noise
            // Using >> 23 (not >>8 then /4096) preserves precision for small amplitudes.
            // _abAmp is frame.AB * speechVolume / 4096: >>20 = >>8(Q8) + >>12(4096)
            if(s->_abAmp_q8 > 0) {
                sampAB = (int32_t)(((int64_t)parallelNoise * s->_abAmp_q8) >> 20);
                if(s->_hissPlace != 0) sampAB = Synthesizer_ShapeHiss(s, sampAB);
            }

            if(s->_pAmp2_q8 > 0) {
                int32_t in2 = (int32_t)(((int64_t)s->_f2A * s->_pAmp2_q8 * parallelNoise) >> 23);
                samp2	    = Synthesizer_fp_iir(32768, s->_f2B, s->_f2C, in2, &s->_f2pD1, &s->_f2pD2);
            }
            if(s->_pAmp3_q8 > 0) {
                int32_t in3 = (int32_t)(((int64_t)s->_f3A * s->_pAmp3_q8 * parallelNoise) >> 23);
                samp3	    = Synthesizer_fp_iir(32768, s->_f3B, s->_f3C, in3, &s->_f3pD1, &s->_f3pD2);
            }
            if(s->_pAmp4_q8 > 0) {
                int32_t in4 = (int32_t)(((int64_t)s->_f4pA * s->_pAmp4_q8 * parallelNoise) >> 23);
                samp4	    = Synthesizer_fp_iir(32768, s->_f4pB, s->_f4pC, in4, &s->_f4pD1, &s->_f4pD2);
            }
            if(s->_pAmp5_q8 > 0) {
                int32_t in5 = (int32_t)(((int64_t)s->_f5pA * s->_pAmp5_q8 * parallelNoise) >> 23);
                samp5	    = Synthesizer_fp_iir(32768, s->_f5pB, s->_f5pC, in5, &s->_f5pD1, &s->_f5pD2);
            }
            if(s->_pAmp6_q8 > 0) {
                int32_t in6 = (int32_t)(((int64_t)s->_f6pA * s->_pAmp6_q8 * parallelNoise) >> 23);
                samp6	    = Synthesizer_fp_iir(32768, s->_f6pB, s->_f6pC, in6, &s->_f6pD1, &s->_f6pD2);
            }

            int32_t sample = cascadeOut + ((sampAB - samp3 + samp4 - samp5 + samp6 - samp2) * 64);

            // Pre-emphasis: y = x - a*x[n-1], a in Q15 (rate-compensated, see ctor)
            if(s->_hfEmph) {
                int32_t pe   = sample - (int32_t)(((int64_t)s->_preemphA_q15 * s->_preemphPrev) >> 15);
                s->_preemphPrev = sample;
                sample	     = (int32_t)(((int64_t)pe * s->_preemphScale_q12) >> 12);
            }

            // Output gain on Q6 sample: product is Q21, rounded >>19 lands at
            // the old x4 output scale but with 1 LSB steps instead of 4.
            int32_t out = (int32_t)(((int64_t)sample * s->_outputGain_q15 + (1 << 18)) >> 19);
            // soft knee above -3 dBFS so shouts and loud notes round off instead of clipping
            if(out > Synthesizer_kKneeLevel || out < -Synthesizer_kKneeLevel) {
                float over = (float)((out < 0 ? -out : out) - Synthesizer_kKneeLevel) / (INT16_MAX - Synthesizer_kKneeLevel);
                int32_t lim = Synthesizer_kKneeLevel + (int32_t)((INT16_MAX - Synthesizer_kKneeLevel) * tanhf(over));
                out	    = out > 0 ? lim : -lim;
            }
            outputBuffer[offset++] = (int16_t)out;

        } else {
            s->_glotPhase	       = 0;
            s->_preemphPrev	       = 0;
            // sound left in the filters would click when speech restarts
            if(identity) {
                for(int i = 0; i <= s->_idP; ++i) s->_lpcSt[i] = 0.0f;
                memset(s->_lowZ, 0, sizeof(s->_lowZ));
                memset(s->_pfS, 0, sizeof(s->_pfS));
                s->_npD1 = s->_npD2 = s->_nzD1 = s->_nzD2 = 0.0f;
            }
            outputBuffer[offset++] = 0;
        }
    }

    // Snap interpolated state to frame targets.
    // Integer delta truncation leaves small residuals (e.g. voiceAmp_q8=10 when
    // target=0), which keep 'active' true and generate faint noise during silence.
    s->_voiceAmp_q8   = tVoiceAmp;
    s->_fricAmp_q8    = tFricAmp;
    s->_abAmp_q8      = tAbAmp;
    s->_pAmp2_q8      = tPAmp2;
    s->_pAmp3_q8      = tPAmp3;
    s->_pAmp4_q8      = tPAmp4;
    s->_pAmp5_q8      = tPAmp5;
    s->_pAmp6_q8      = tPAmp6;
    s->_vibDepth_q8   = tVibDepth;
    s->_vibRate_q8    = tVibRate;
    s->_tremDepth_q15 = tTremDepth;
    s->_tremRate_q8   = tTremRate;
    s->_asp_q15       = tAsp;
    s->_tilt_q15      = tTilt;
    s->_f1r	       = f1T_r;
    s->_f1cosw	       = f1T_cw;
    s->_f2r	       = f2T_r;
    s->_f2cosw	       = f2T_cw;
    s->_f3r	       = f3T_r;
    s->_f3cosw	       = f3T_cw;
    s->_f1b0	       = f1T_b0;
    s->_f1b1	       = f1T_b1;
    s->_f2b0	       = f2T_b0;
    s->_f2b1	       = f2T_b1;
    s->_f3b0	       = f3T_b0;
    s->_f3b1	       = f3T_b1;
    // integer steps leave a remainder, unsnapped the zero drifts off the pole it cancels
    s->_nzA	       = nzTA_q;
    s->_nzB	       = nzTB_q;
    s->_nzC	       = nzTC_q;
    s->_nasalNorm_q15 = tNasalNorm_q15;
    // Keep F2/F3 Q15 in sync with snapped r/cos.
    s->_f2B = (int32_t)(2.0f * s->_f2r * s->_f2cosw * 32768.0f);
    s->_f2C = -(int32_t)(s->_f2r * s->_f2r * 32768.0f);
    s->_f2A = 32768 - s->_f2B - s->_f2C;
    s->_f3B = (int32_t)(2.0f * s->_f3r * s->_f3cosw * 32768.0f);
    s->_f3C = -(int32_t)(s->_f3r * s->_f3r * 32768.0f);
    s->_f3A = 32768 - s->_f3B - s->_f3C;
}

void Synthesizer_Free(SynthesizerState* s) {
    arrfree(s->_lpcK);
    arrfree(s->_lpcSt);
    arrfree(s->_lpcDk);
    arrfree(s->_idTrig);
    arrfree(s->_idCorr);
    arrfree(s->_idWarp);
    arrfree(s->_idAdd);
    arrfree(s->_idPower);
    arrfree(s->_idHpc);
    arrfree(s->_idFixPower);
    arrfree(s->_idWork);
}
