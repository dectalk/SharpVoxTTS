/*
 * FujisakiPitchModel.h - Fujisaki-Bartman phrase + accent command filters.
 *
 * Ported from TGSpeechBox (https://github.com/tgeczy/TGSpeechBox/),
 * src/pitchModel.h - "Fujisaki-Bartman pitch contour model for the DSP".
 * Copyright 2025-2026 Tamas Geczy. Licensed under the MIT License.
 * See LICENSE for details.
 *
 * SharpVox adaptation: the filters are stepped once per synthesis frame
 * (5 ms) instead of once per audio sample, so all lengths are expressed
 * in frames. The default time constants preserve the original sample-based
 * timing (phrase rise to peak ~193 ms, accent attack ~46 ms, accent
 * pulse ~340 ms). The reference returns exp(y1 + y2); this port returns
 * the raw log-domain sum so the caller can convert into its own pitch
 * scale without an exp/log round trip.
 */

#ifndef SHARPVOX_FUJISAKI_PITCH_MODEL_H
#define SHARPVOX_FUJISAKI_PITCH_MODEL_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Fujisaki-Bartman pitch contour model (DSP side).
//
//   phrase command: one-frame impulse    -> 2nd-order IIR (rise ~193 ms)
//   accent command: rectangular pulse    -> 2nd-order IIR (attack ~46 ms)
//   F0(t) = base(t) * exp(phraseResp(t) + accentResp(t))
//
// Step() returns the log-domain sum (y1 + y2) in nepers.  In a
// logarithmic pitch scale the exp() multiplier becomes a linear
// addition, so the caller adds (y1 + y2) * pitchUnitsPerNeper to its
// baseline pitch.
//
// Functions stay static inline, as they were, so inlining into the caller is unchanged.

// Default time constants in 5 ms frames.
#define FujisakiPitchModel_kDefaultPhraseLenFrames ((int32_t)39) // ~193 ms rise to peak
#define FujisakiPitchModel_kDefaultAccentLenFrames ((int32_t)9)	 // ~46 ms attack
#define FujisakiPitchModel_kDefaultAccentDurFrames ((int32_t)68) // ~340 ms pulse

// critically damped, unity gain
#define FujisakiPitchModel_kLevelPole 0.7165 // exp(-1 / 3), 3 frame time constant
#define FujisakiPitchModel_kLa	      ((1.0 - FujisakiPitchModel_kLevelPole) * (1.0 - FujisakiPitchModel_kLevelPole))
#define FujisakiPitchModel_kLb	      (2.0 * FujisakiPitchModel_kLevelPole)
#define FujisakiPitchModel_kLc	      (-FujisakiPitchModel_kLevelPole * FujisakiPitchModel_kLevelPole)

typedef struct FujisakiPitchModel {
    // Phrase filter coefficients
    double _pa, _pb, _pc;
    // Accent filter coefficients
    double _aa, _ab, _ac;
    double _level, _lx1, _lx2;
    // Past outputs
    double _px1, _px2;
    double _ax1, _ax2;
    // Impulse / pulse state
    double  _phr;
    double  _acc;
    int32_t _countdown;
} FujisakiPitchModel;

static inline void FujisakiPitchModel_Reset(FujisakiPitchModel* m) {
    m->_level = m->_lx1 = m->_lx2 = 0.0;
    m->_pa = m->_pb = m->_pc = 0.0;
    m->_aa = m->_ab = m->_ac = 0.0;
    m->_px1 = m->_px2 = 0.0;
    m->_ax1 = m->_ax2 = 0.0;
    m->_phr	      = 0.0;
    m->_acc	      = 0.0;
    m->_countdown     = 0;
}

// Same state Reset gives
static inline void FujisakiPitchModel_Init(FujisakiPitchModel* m) {
    FujisakiPitchModel_Reset(m);
}

static inline void FujisakiPitchModel_DesignPhrase(FujisakiPitchModel* m, int32_t l) {
    // l is the length to reach the peak (in frames).
    if(l < 1) l = 1;
    const double nf = -1.0 / (double)l;
    const double r  = exp(nf);
    const double c  = -(r * r);
    const double b  = 2.0 * r;
    const double p  = exp(exp(1.0) * nf); // gain compensation
    const double a  = 1.0 - b * p - c * p;
    m->_pa	    = a;
    m->_pb	    = b;
    m->_pc	    = c;
}

static inline void FujisakiPitchModel_DesignAccent(FujisakiPitchModel* m, int32_t l) {
    // l is the length to reach the peak (in frames).
    if(l < 1) l = 1;
    const double nf = -1.0 / (double)l;
    const double r  = exp(nf);
    const double c  = -(r * r);
    const double b  = 2.0 * r;
    const double a  = 1.0 - b - c;
    m->_aa	    = a;
    m->_ab	    = b;
    m->_ac	    = c;
}

// Trigger a phrase command: one-frame impulse of amplitude a
// (nepers).  phraseLenFrames is the rise time to the peak;
// 0 keeps the current design.
static inline void FujisakiPitchModel_Phrase(FujisakiPitchModel* m, double a, int32_t phraseLenFrames) {
    if(!(a > 0.0)) {
        return;
    }
    m->_phr = a;
    if(phraseLenFrames > 0) {
        FujisakiPitchModel_DesignPhrase(m, phraseLenFrames);
    }
}

// Trigger an accent command: rectangular pulse of height a
// (nepers) held for durationFrames frames, shaped by the accent
// filter.  accentLenFrames is the attack time; 0 keeps the
// current design.
static inline void FujisakiPitchModel_Accent(FujisakiPitchModel* m, double a, int32_t durationFrames, int32_t accentLenFrames) {
    if(!(a > 0.0)) {
        return;
    }
    m->_acc	  = a;
    m->_countdown = (durationFrames > 0) ? durationFrames : FujisakiPitchModel_kDefaultAccentDurFrames;
    if(accentLenFrames > 0) {
        FujisakiPitchModel_DesignAccent(m, accentLenFrames);
    }
}

// continuous accent command (nepers, may be negative), own filter so pulses add on top
static inline void FujisakiPitchModel_Level(FujisakiPitchModel* m, double a) {
    m->_level = a;
}
static inline void FujisakiPitchModel_PrimeLevel(FujisakiPitchModel* m, double a) {
    m->_level = m->_lx1 = m->_lx2 = a;
}

// sum of phrase, accent and level responses (nepers)
static inline double FujisakiPitchModel_Step(FujisakiPitchModel* m) {
    // Phrase command (impulse)
    const double y1 = m->_pa * m->_phr + m->_pb * m->_px1 + m->_pc * m->_px2;
    m->_px2	    = m->_px1;
    m->_px1	    = y1;
    m->_phr	    = 0.0;

    // Accent command (rectangular pulse while countdown > 0)
    double aimp = 0.0;
    if(m->_countdown > 0) {
        aimp = m->_acc;
        m->_countdown -= 1;
    }
    const double y2 = m->_aa * aimp + m->_ab * m->_ax1 + m->_ac * m->_ax2;
    m->_ax2	    = m->_ax1;
    m->_ax1	    = y2;

    const double y3 = FujisakiPitchModel_kLa * m->_level + FujisakiPitchModel_kLb * m->_lx1 + FujisakiPitchModel_kLc * m->_lx2;
    m->_lx2	    = m->_lx1;
    m->_lx1	    = y3;

    return y1 + y2 + y3;
}

// Current filter responses (nepers) for diagnostics.
static inline double FujisakiPitchModel_PhraseResp(const FujisakiPitchModel* m) {
    return m->_px1;
}
static inline double FujisakiPitchModel_AccentResp(const FujisakiPitchModel* m) {
    return m->_ax1;
}

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_FUJISAKI_PITCH_MODEL_H
