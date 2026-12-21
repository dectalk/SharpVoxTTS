#include <emscripten.h>
#include <emscripten/bind.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <stdexcept>

#include "../../platform/lib/SharpVox.h"
#include "../../include/AudioProcessor.h"
#include "../../include/VoicePresets.h"

using namespace emscripten;

//  JS callbacks (all run in worker context  communicate via postMessage) 

EM_JS(void, js_init_audio, (int sr), {
    self.postMessage({ type: 'initAudio', sr: sr });
});

EM_JS(void, js_play_pcm, (const int16_t* ptr, int numSamples, int sr), {
    const pcm = HEAPU8.slice(ptr, ptr + numSamples * 2);
    self.postMessage({ type: 'playPcm', pcm: pcm, sr: sr }, [pcm.buffer]);
});

EM_JS(void, js_stop_audio, (), {
    self.postMessage({ type: 'stopAudio' });
});

EM_JS(void, js_stop_phoneme_tracking, (), {
    self.postMessage({ type: 'stopPhonemeTracking' });
});

EM_JS(void, js_start_phoneme_tracking, (const char* codes, const char* times, double playAt), {
    // playAt is determined on the main thread from when initAudio was received
    self.postMessage({ type: 'startPhonemeTracking', codes: UTF8ToString(codes), times: UTF8ToString(times) });
});

EM_JS(void, js_update_status, (const char* msg), {
    self.postMessage({ type: 'updateStatus', msg: UTF8ToString(msg) });
});

EM_JS(void, js_update_phonemes, (const char* json, int idx), {
    self.postMessage({ type: 'updatePhonemes', json: UTF8ToString(json), idx: idx });
});

EM_JS(void, js_update_all_params, (const char* json), {
    self.postMessage({ type: 'updateAllParams', json: UTF8ToString(json) });
});

EM_JS(void, js_download_bytes, (const uint8_t* ptr, int len, const char* filename, const char* mime), {
    const data = HEAPU8.slice(ptr, ptr + len);
    self.postMessage({ type: 'downloadBytes', data: data, filename: UTF8ToString(filename), mime: UTF8ToString(mime) }, [data.buffer]);
});

EM_JS(void, js_download_file, (const char* filename, const char* content), {
    self.postMessage({ type: 'downloadFile', filename: UTF8ToString(filename), content: UTF8ToString(content) });
});

EM_JS(void, js_render_result, (int requestId, const uint8_t* pcm, int pcmLen, int sr,
                               const char* codesJson, const char* timesJson), {
    const data = HEAPU8.slice(pcm, pcm + pcmLen);
    self.postMessage({
        type: 'renderResult', requestId: requestId, pcm: data, sr: sr,
        codesJson: UTF8ToString(codesJson), timesJson: UTF8ToString(timesJson)
    }, [data.buffer]);
});

EM_JS(void, js_render_error, (int requestId, const char* msg), {
    self.postMessage({ type: 'renderResult', requestId: requestId, error: UTF8ToString(msg) });
});

EM_JS(void, js_start_video_export, (const uint8_t* pcm, int pcmLen, int sr,
                                     const char* eventsJson, const char* timesJson,
                                     const char* wordTimesJson, float duration,
                                     const char* sourceText,
                                     const char* lipsyncTimesJson,
                                     const char* lipsyncV1Json,
                                     const char* lipsyncV2Json), {
    const data = HEAPU8.slice(pcm, pcm + pcmLen);
    self.postMessage({
        type: 'startVideoExport',
        pcm: data, sr: sr,
        eventsJson: UTF8ToString(eventsJson),
        timesJson: UTF8ToString(timesJson),
        wordTimesJson: UTF8ToString(wordTimesJson),
        duration: duration,
        sourceText: UTF8ToString(sourceText),
        lipsyncTimesJson: UTF8ToString(lipsyncTimesJson),
        lipsyncV1Json: UTF8ToString(lipsyncV1Json),
        lipsyncV2Json: UTF8ToString(lipsyncV2Json)
    }, [data.buffer]);
});

//  Helpers 

static std::vector<uint8_t> buildWav(const std::vector<int16_t>& samples, int sampleRate) {
    int dataBytes = (int)(samples.size() * 2);
    std::vector<uint8_t> buf(44 + dataBytes);
    auto u32 = [&](int off, uint32_t v) {
        buf[off]   = v & 0xFF; buf[off+1] = (v>>8)  & 0xFF;
        buf[off+2] = (v>>16) & 0xFF; buf[off+3] = (v>>24) & 0xFF;
    };
    auto u16 = [&](int off, uint16_t v) {
        buf[off] = v & 0xFF; buf[off+1] = (v>>8) & 0xFF;
    };
    std::memcpy(buf.data() +  0, "RIFF", 4); u32( 4, 36 + dataBytes);
    std::memcpy(buf.data() +  8, "WAVE", 4);
    std::memcpy(buf.data() + 12, "fmt ", 4); u32(16, 16);
    u16(20, 1); u16(22, 1);
    u32(24, sampleRate); u32(28, sampleRate * 2);
    u16(32, 2); u16(34, 16);
    std::memcpy(buf.data() + 36, "data", 4); u32(40, dataBytes);
    std::memcpy(buf.data() + 44, samples.data(), dataBytes);
    return buf;
}

static void applyVolume(std::vector<int16_t>& samples, float volume) {
    if (std::fabs(volume - 1.0f) < 0.001f) return;
    for (auto& s : samples) {
        float v = s * volume;
        if (v >  32767.0f) v =  32767.0f;
        if (v < -32768.0f) v = -32768.0f;
        s = (int16_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
    }
}

static std::string jsonStr(const char* s) {
    std::string r = "\"";
    for (; s && *s; ++s) {
        switch (*s) {
            case '"':  r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n";  break;
            default:   r += *s;     break;
        }
    }
    return r + '"';
}

static const char* phonemeName(int16_t id) {
    if (id < 0 || id >= AudioProcessor_PhonemeNamesCount) return nullptr;
    return AudioProcessor_PhonemeNamesTable[id];
}

static void visemeFor(int16_t ph, const char*& v1, const char*& v2) {
    v1 = ""; v2 = "";
    if (ph == _IY_ || ph == _IH_ || ph == _AX_ || ph == _IX_) { v1 = "vrc.v_ih"; return; }
    if (ph == _EH_ || ph == _AE_ || ph == _EY_) { v1 = "vrc.v_e"; return; }
    if (ph == _AH_ || ph == _AA_) { v1 = "vrc.v_aa"; return; }
    if (ph == _AO_) { v1 = "vrc.v_oh"; return; }
    if (ph == _UH_ || ph == _UW_) { v1 = "vrc.v_ou"; return; }
    if (ph == _ER_ || ph == _XR_ || ph == _RX_) { v1 = "vrc.v_nn"; return; }
    if (ph == _AY_) { v1 = "vrc.v_aa"; v2 = "vrc.v_ih"; return; }
    if (ph == _OY_) { v1 = "vrc.v_oh"; v2 = "vrc.v_ih"; return; }
    if (ph == _AW_) { v1 = "vrc.v_aa"; v2 = "vrc.v_ou"; return; }
    if (ph == _OW_) { v1 = "vrc.v_oh"; v2 = "vrc.v_ou"; return; }
    if (ph == _YU_) { v1 = "vrc.v_nn"; v2 = "vrc.v_ou"; return; }
    if (ph == _IR_) { v1 = "vrc.v_ih"; v2 = "vrc.v_nn"; return; }
    if (ph == _AR_) { v1 = "vrc.v_aa"; v2 = "vrc.v_nn"; return; }
    if (ph == _OR_) { v1 = "vrc.v_oh"; v2 = "vrc.v_nn"; return; }
    if (ph == _UR_) { v1 = "vrc.v_ou"; v2 = "vrc.v_nn"; return; }
    if (ph == _M_  || ph == _P_ || ph == _B_) { v1 = "vrc.v_pp"; return; }
    if (ph == _F_  || ph == _V_) { v1 = "vrc.v_ff"; return; }
    if (ph == _TH_ || ph == _DH_) { v1 = "vrc.v_th"; return; }
    if (ph == _S_  || ph == _Z_  || ph == _T_ ||
        ph == _D_  || ph == _DX_) { v1 = "vrc.v_dd"; return; }
    if (ph == _SH_ || ph == _ZH_ || ph == _CH_ || ph == _JH_) { v1 = "vrc.v_ch"; return; }
    if (ph == _N_  || ph == _NG_ || ph == _K_ ||
        ph == _G_  || ph == _Y_  || ph == _R_ ||
        ph == _HH_ || ph == _EN_) { v1 = "vrc.v_nn"; return; }
    if (ph == _L_  || ph == _LX_ || ph == _EL_) { v1 = "vrc.v_dd"; return; }
    if (ph == _W_) { v1 = "vrc.v_ou"; return; }
    if (ph == _JP_A_) { v1 = "vrc.v_aa"; return; }
    if (ph == _JP_I_) { v1 = "vrc.v_ih"; return; }
    if (ph == _JP_U_) { v1 = "vrc.v_ou"; return; }
    if (ph == _JP_E_) { v1 = "vrc.v_e";  return; }
    if (ph == _JP_O_) { v1 = "vrc.v_oh"; return; }
}

//  Interop class 

static std::vector<SharpVoxSpeaker_PhonemeEvent> PhonemeEventList(const SharpVoxSpeakerState* s) {
    int32_t n = 0;
    const SharpVoxSpeaker_PhonemeEvent* e = SharpVoxSpeaker_PhonemeEvents(s, &n);
    return std::vector<SharpVoxSpeaker_PhonemeEvent>(e, e + n);
}

static std::vector<std::string> PhonemizeWordList(SharpVoxSpeakerState* s, const std::string& word) {
    std::vector<std::string> out;
    int32_t n = 0;
    char* names = SharpVoxSpeaker_PhonemizeWord(s, word.c_str(), &n);
    for (const char* p = names; n-- > 0; p += std::strlen(p) + 1) out.push_back(p);
    SharpVoxSpeaker_FreePhonemes(names);
    return out;
}

class SharpVoxInterop {
public:
    SharpVoxInterop() { SharpVoxSpeaker_Init(&_speaker); }
    ~SharpVoxInterop() { SharpVoxSpeaker_Free(&_speaker); }
    SharpVoxInterop(const SharpVoxInterop&) = delete;
    SharpVoxInterop& operator=(const SharpVoxInterop&) = delete;

    void Initialize() { syncAllParamsToUi(); }

    void SetMode(bool klattsch) {
        _klattschMode = klattsch;
        _speaker.KlattschMode = false;
    }

    void UpdateParam(const std::string& name, const std::string& value) {
        try {
            float fv = std::stof(value);
            int   iv = (int)fv;
            // clang-format off
            if      (name == "sampleRate")     { _sampleRate = iv; return; }
            else if (name == "OutputVolume")   { _outputVolume = fv; return; }
            else if (name == "TractScale")     { SharpVoxSpeaker_SetTractScale(&_speaker, fv); return; }
            else if (name == "klBaseF0")       { _speaker.KlBaseF0 = fv; return; }
            else if (name == "klRate")         { _speaker.KlRate = fv; return; }
            else if (name == "klAsp")          { _speaker.KlAsp = fv; return; }
            else if (name == "klTilt")         { _speaker.KlTilt = fv; return; }
            else if (name == "klEffort")       { _speaker.KlEffort = fv; return; }
            else if (name == "Rate")           { _speaker.Rate = iv; }
            else if (name == "PitchHz")        { _speaker.PitchHz = iv; }
            else if (name == "VoiceType")      { SharpVoxSpeaker_SetFemale(&_speaker, iv != 0); }
            else if (name == "VGain")          { SharpVoxSpeaker_SetVoicingGain(&_speaker, iv); }
            else if (name == "AGain")          { SharpVoxSpeaker_SetAspirationGain(&_speaker, iv); }
            else if (name == "ACycle")         { SharpVoxSpeaker_SetAspirationCycle(&_speaker, iv); }
            else if (name == "TremoloDepth")   { SharpVoxSpeaker_SetTremoloDepth(&_speaker, iv); }
            else if (name == "TremoloRate")    { SharpVoxSpeaker_SetTremoloRate(&_speaker, iv); }
            else if (name == "VibratoDepth")   { SharpVoxSpeaker_SetVibratoDepth(&_speaker, iv); }
            else if (name == "VibratoDepth1")  { SharpVoxSpeaker_SetVibratoDepth1(&_speaker, iv); }
            else if (name == "VibratoDepth2")  { SharpVoxSpeaker_SetVibratoDepth2(&_speaker, iv); }
            else if (name == "VibratoRate")    { SharpVoxSpeaker_SetVibratoRate(&_speaker, iv); }
            else if (name == "Jitter")         { SharpVoxSpeaker_SetJitter(&_speaker, iv); }
            else if (name == "Shimmer")        { SharpVoxSpeaker_SetShimmer(&_speaker, iv); }
            else if (name == "Diplophonia")    { SharpVoxSpeaker_SetDiplophonia(&_speaker, iv); }
            else if (name == "FryAmount")      { SharpVoxSpeaker_SetFryAmount(&_speaker, iv); }
            else if (name == "SubglottalAmt")  { SharpVoxSpeaker_SetSubglottalAmt(&_speaker, iv); }
            else if (name == "BreathAmt")      { SharpVoxSpeaker_SetBreathAmt(&_speaker, iv); }
            else if (name == "OpenQuotient")   { SharpVoxSpeaker_SetOpenQuotient(&_speaker, iv); }
            else if (name == "OQStressLink")   { SharpVoxSpeaker_SetOQStressLink(&_speaker, iv); }
            else if (name == "OQF0Link")       { SharpVoxSpeaker_SetOQF0Link(&_speaker, iv); }
            else if (name == "LarynxOffset")   { SharpVoxSpeaker_SetLarynxOffset(&_speaker, iv); }
            else if (name == "PharyngealAmt")  { SharpVoxSpeaker_SetPharyngealAmt(&_speaker, iv); }
            else if (name == "PitchOffsetHz")  { SharpVoxSpeaker_SetPitchOffsetHz(&_speaker, iv); }
            else if (name == "LipRounding")    { SharpVoxSpeaker_SetLipRounding(&_speaker, iv); }
            else if (name == "OnsetHardness")  { SharpVoxSpeaker_SetOnsetHardness(&_speaker, iv); }
            else if (name == "NGain")          { SharpVoxSpeaker_SetNGain(&_speaker, iv); }
            else if (name == "F4Freq")         { SharpVoxSpeaker_SetF4Freq(&_speaker, iv); }
            else if (name == "F4BW")           { SharpVoxSpeaker_SetF4BW(&_speaker, iv); }
            else if (name == "F5Freq")         { SharpVoxSpeaker_SetF5Freq(&_speaker, iv); }
            else if (name == "F5BW")           { SharpVoxSpeaker_SetF5BW(&_speaker, iv); }
            else if (name == "BwGain1")        { SharpVoxSpeaker_SetBwGain1(&_speaker, iv); }
            else if (name == "BwGain2")        { SharpVoxSpeaker_SetBwGain2(&_speaker, iv); }
            else if (name == "BwGain3")        { SharpVoxSpeaker_SetBwGain3(&_speaker, iv); }
            else if (name == "NasalBase")      { SharpVoxSpeaker_SetNasalBase(&_speaker, iv); }
            else if (name == "NasalTarg")      { SharpVoxSpeaker_SetNasalTarg(&_speaker, iv); }
            else if (name == "NasalBW")        { SharpVoxSpeaker_SetNasalBW(&_speaker, iv); }
            else if (name == "PitchRange")     { SharpVoxSpeaker_SetPitchRange(&_speaker, iv); }
            else if (name == "StressGain")     { SharpVoxSpeaker_SetStressGain(&_speaker, iv); }
            else if (name == "Intonation")     { SharpVoxSpeaker_SetIntonation(&_speaker, iv); }
            else if (name == "RiseAmt1")       { SharpVoxSpeaker_SetRiseAmt1(&_speaker, iv); }
            else if (name == "Assertiveness")  { SharpVoxSpeaker_SetAssertiveness(&_speaker, iv); }
            else if (name == "BaselineFall")   { SharpVoxSpeaker_SetBaselineFall(&_speaker, iv); }
            else if (name == "UptalkAmt")      { SharpVoxSpeaker_SetUptalkAmt(&_speaker, iv); }
            else if (name == "StressEarly")    { SharpVoxSpeaker_SetStressEarly(&_speaker, iv); }
            else if (name == "BreakStrength")  { SharpVoxSpeaker_SetBreakStrength(&_speaker, iv); }
            else if (name == "EmphasisBoost")  { SharpVoxSpeaker_SetEmphasisBoost(&_speaker, iv); }
            else if (name == "VocalConfidence"){ SharpVoxSpeaker_SetVocalConfidence(&_speaker, iv); }
            // clang-format on
        } catch (...) {}
    }

    void Speak(const std::string& text) {
        if (text.empty()) return;
        js_stop_phoneme_tracking();
        js_stop_audio();
        js_update_status("processing...");
        js_update_phonemes("[]", -1);
        try {
            prepareEngine();
            _speaker.KlattschMode = false;

            struct Ctx { SharpVoxInterop* self; int32_t totalSamples; };
            Ctx ctx { this, 0 };

            js_init_audio(_sampleRate);
            SharpVoxSpeaker_SpeakWithEvents(&_speaker, buildSynText(text).c_str(),
                [](SharpVoxSpeakerState* /*speaker*/, const int16_t* buf, int32_t len,
                   const SharpVoxSpeaker_PhonemeEvent* /*events*/, int32_t /*count*/,
                   const SharpVoxSpeaker_FormantEvent* /*formants*/, int32_t /*formantCount*/, void* ud) {
                    auto* c = static_cast<Ctx*>(ud);
                    if (std::fabs(c->self->_outputVolume - 1.0f) > 0.001f) {
                        std::vector<int16_t> chunk(buf, buf + len);
                        applyVolume(chunk, c->self->_outputVolume);
                        js_play_pcm(chunk.data(), len, c->self->_sampleRate);
                    } else {
                        js_play_pcm(buf, len, c->self->_sampleRate);
                    }
                    c->totalSamples += len;
                },
                &ctx);

            const auto& allEvents = PhonemeEventList(&_speaker);
            buildPhonemeJson(allEvents.data(), (int32_t)allEvents.size());
            js_update_phonemes(_codesJson.c_str(), -1);

            char status[128];
            int ms = _sampleRate > 0 ? (int)((int64_t)ctx.totalSamples * 1000 / _sampleRate) : 0;
            std::snprintf(status, sizeof(status), "ready - %d ms, %d phonemes", ms, (int)_phonCodes.size());
            js_update_status(status);

            if (!_phonCodes.empty()) {
                js_start_phoneme_tracking(_codesJson.c_str(), _timesJson.c_str(), 0.0);
            }
        } catch (const std::exception& e) {
            std::string err = std::string("error: ") + e.what();
            js_update_status(err.c_str());
        }
    }

    void AuditionPhoneme(const std::string& code) {
        js_stop_phoneme_tracking();
        js_stop_audio();
        try {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "[:klattsch on] b%.0f r%.0f %s [:klattsch off]",
                (double)_speaker.KlBaseF0, (double)_speaker.KlRate, code.c_str());
            prepareEngine();
            _speaker.KlattschMode = false;
            struct AudCtx { SharpVoxInterop* self; };
            AudCtx audCtx { this };
            js_init_audio(_sampleRate);
            SharpVoxSpeaker_Speak(&_speaker, buf, [](SharpVoxSpeakerState* /*speaker*/, const int16_t* chunk, int32_t len, void* ud) {
                auto* c = static_cast<AudCtx*>(ud);
                if (std::fabs(c->self->_outputVolume - 1.0f) > 0.001f) {
                    std::vector<int16_t> tmp(chunk, chunk + len);
                    applyVolume(tmp, c->self->_outputVolume);
                    js_play_pcm(tmp.data(), len, c->self->_sampleRate);
                } else {
                    js_play_pcm(chunk, len, c->self->_sampleRate);
                }
            }, &audCtx);
        } catch (...) {}
    }

    void StopBtn() {
        js_stop_phoneme_tracking();
        js_stop_audio();
        js_update_status("stopped");
    }

    void DownloadWav(const std::string& text) {
        if (text.empty()) return;
        try {
            prepareEngine();
            _speaker.KlattschMode = false;
            std::vector<int16_t> samples;
            SharpVoxSpeaker_Speak(&_speaker, buildSynText(text).c_str(), [](SharpVoxSpeakerState* /*speaker*/, const int16_t* buf, int32_t len, void* ud) {
                auto* s = static_cast<std::vector<int16_t>*>(ud);
                s->insert(s->end(), buf, buf + len);
            }, &samples);
            applyVolume(samples, _outputVolume);
            auto wav = buildWav(samples, _sampleRate);
            js_download_bytes(wav.data(), (int)wav.size(), "speech.wav", "audio/wav");
        } catch (...) {}
    }

    void ExportVideo(const std::string& text) {
        if (text.empty()) return;
        try {
            _speaker.SampleRate = _sampleRate;
            SharpVoxSpeaker_ApplyVoiceInPlace(&_speaker);
            _speaker.KlattschMode = false;

            std::vector<int16_t> samples;
            std::string codesJson, timesJson, wordTimesJson;
            std::string lsTimesJson, lsV1Json, lsV2Json;
            codesJson    = "["; timesJson    = "["; wordTimesJson = "[";
            lsTimesJson  = "["; lsV1Json     = "["; lsV2Json      = "[";
            bool firstCode = true, firstWord = true, firstLs = true;

            struct Ctx { SharpVoxInterop* self; std::vector<int16_t>* samples; };
            Ctx ctx { this, &samples };

            SharpVoxSpeaker_SpeakWithEvents(&_speaker, buildSynText(text).c_str(),
                [](SharpVoxSpeakerState* /*speaker*/, const int16_t* buf, int32_t len,
                   const SharpVoxSpeaker_PhonemeEvent* /*events*/, int32_t /*count*/,
                   const SharpVoxSpeaker_FormantEvent* /*formants*/, int32_t /*formantCount*/, void* ud) {
                    auto* c = static_cast<Ctx*>(ud);
                    c->samples->insert(c->samples->end(), buf, buf + len);
                },
                &ctx);

            // Process phoneme events from the speaker's stored list
            const auto& events = PhonemeEventList(&_speaker);
            for (const auto& e : events) {
                const char* v1; const char* v2;
                visemeFor(e.Phoneme, v1, v2);

                char timeBuf[32];
                std::snprintf(timeBuf, sizeof(timeBuf), "%g", (double)e.TimeSeconds);

                // lipsync: all events
                if (!firstLs) { lsTimesJson += ','; lsV1Json += ','; lsV2Json += ','; }
                firstLs = false;
                lsTimesJson += timeBuf;
                lsV1Json    += jsonStr(v1);
                lsV2Json    += jsonStr(v2);

                if (e.Phoneme == _SIL_) { continue; }

                const char* name = phonemeName(e.Phoneme);
                if (!name) { continue; }

                if (!firstCode) { codesJson += ','; timesJson += ','; }
                firstCode = false;
                codesJson += jsonStr(name);
                timesJson += timeBuf;

                if (e.IsWordStart) {
                    if (!firstWord) { wordTimesJson += ','; }
                    firstWord = false;
                    wordTimesJson += timeBuf;
                }
            }

            codesJson += ']'; timesJson += ']'; wordTimesJson += ']';
            lsTimesJson += ']'; lsV1Json += ']'; lsV2Json += ']';

            applyVolume(samples, _outputVolume);
            float duration = (float)samples.size() / (float)_sampleRate;

            js_start_video_export(
                reinterpret_cast<const uint8_t*>(samples.data()),
                (int)(samples.size() * 2),
                _sampleRate,
                codesJson.c_str(), timesJson.c_str(),
                wordTimesJson.c_str(), duration, text.c_str(),
                lsTimesJson.c_str(), lsV1Json.c_str(), lsV2Json.c_str());
        } catch (const std::exception& e) {
            std::string err = std::string("error: ") + e.what();
            js_update_status(err.c_str());
        }
    }

    // Render text to a PCM buffer off the audio path and post it back with
    // all phoneme events (SIL included), so JS callers like the MIDI
    // converter can mix voices and drive per-tile overlays themselves.
    // The text is rendered as-is: callers supply their own [:klattsch on].
    void RenderBuffer(int requestId, const std::string& text) {
        try {
            prepareEngine();
            _speaker.KlattschMode = false;

            std::vector<int16_t> samples;
            SharpVoxSpeaker_SpeakWithEvents(&_speaker, text.c_str(),
                [](SharpVoxSpeakerState* /*speaker*/, const int16_t* buf, int32_t len,
                   const SharpVoxSpeaker_PhonemeEvent* /*events*/, int32_t /*count*/,
                   const SharpVoxSpeaker_FormantEvent* /*formants*/, int32_t /*formantCount*/, void* ud) {
                    auto* s = static_cast<std::vector<int16_t>*>(ud);
                    s->insert(s->end(), buf, buf + len);
                },
                &samples);

            std::string codesJson = "[", timesJson = "[";
            bool first = true;
            for (const auto& e : PhonemeEventList(&_speaker)) {
                const char* name = e.Phoneme == _SIL_ ? "SIL" : phonemeName(e.Phoneme);
                if (!name) { continue; }
                if (!first) { codesJson += ','; timesJson += ','; }
                first = false;
                codesJson += jsonStr(name);
                char timeBuf[32];
                std::snprintf(timeBuf, sizeof(timeBuf), "%g", (double)e.TimeSeconds);
                timesJson += timeBuf;
            }
            codesJson += ']'; timesJson += ']';

            js_render_result(requestId,
                reinterpret_cast<const uint8_t*>(samples.data()),
                (int)(samples.size() * 2), _sampleRate,
                codesJson.c_str(), timesJson.c_str());
        } catch (const std::exception& e) {
            js_render_error(requestId, e.what());
        } catch (...) {
            js_render_error(requestId, "render failed");
        }
    }

    void OnPresetChange(const std::string& val) {
        VoiceData v;
        VoiceData_Init(&v);
        bool ok = false;
        if (val == "baseline") {
            VoiceData_Init(&v);
            ok = true;
        } else {
            ok = VoicePresets_TryGet(val.c_str(), &v);
        }
        if (!ok) {
            js_update_status(("unknown voice: " + val).c_str());
            return;
        }
        applyVoiceData(v);
        syncAllParamsToUi();
    }

    void ExportPreset() {
        std::string sb = "{\n";
        bool first = true;
        auto KS = [&](const char* k, int v) {
            if (!first) sb += ",\n"; first = false;
            char tmp[64];
            std::snprintf(tmp, sizeof(tmp), "  \"%s\": %d", k, v);
            sb += tmp;
        };
        auto KF = [&](const char* k, float v) {
            if (!first) sb += ",\n"; first = false;
            char tmp[80];
            std::snprintf(tmp, sizeof(tmp), "  \"%s\": %g", k, (double)v);
            sb += tmp;
        };
        KS("Rate", _speaker.Rate);
        KS("PitchHz", _speaker.PitchHz);
        KF("TractScale", SharpVoxSpeaker_GetTractScale(&_speaker));
        KS("VoiceType", SharpVoxSpeaker_GetFemale(&_speaker) ? 1 : 0);
        KS("VoicingGain",    SharpVoxSpeaker_GetVoicingGain(&_speaker));
        KS("AspirationGain", SharpVoxSpeaker_GetAspirationGain(&_speaker));
        KS("AspirationCycle",SharpVoxSpeaker_GetAspirationCycle(&_speaker));
        KS("TremoloDepth",   SharpVoxSpeaker_GetTremoloDepth(&_speaker));
        KS("TremoloRate",    SharpVoxSpeaker_GetTremoloRate(&_speaker));
        KS("VibratoDepth",   SharpVoxSpeaker_GetVibratoDepth1(&_speaker));
        KS("VibratoDepth2",  SharpVoxSpeaker_GetVibratoDepth2(&_speaker));
        KS("VibratoRate",    SharpVoxSpeaker_GetVibratoRate(&_speaker));
        KS("Jitter",         SharpVoxSpeaker_GetJitter(&_speaker));
        KS("Shimmer",        SharpVoxSpeaker_GetShimmer(&_speaker));
        KS("Diplophonia",    SharpVoxSpeaker_GetDiplophonia(&_speaker));
        KS("FryAmount",      SharpVoxSpeaker_GetFryAmount(&_speaker));
        KS("SubglottalAmt",  SharpVoxSpeaker_GetSubglottalAmt(&_speaker));
        KS("BreathAmt",      SharpVoxSpeaker_GetBreathAmt(&_speaker));
        KS("IdentityProfile", SharpVoxSpeaker_GetIdentityProfile(&_speaker));
        KS("OpenQuotient",   SharpVoxSpeaker_GetOpenQuotient(&_speaker));
        KS("OQStressLink",   SharpVoxSpeaker_GetOQStressLink(&_speaker));
        KS("OQF0Link",       SharpVoxSpeaker_GetOQF0Link(&_speaker));
        KS("LarynxOffset",   SharpVoxSpeaker_GetLarynxOffset(&_speaker));
        KS("PharyngealAmt",  SharpVoxSpeaker_GetPharyngealAmt(&_speaker));
        KS("PitchOffsetHz",  SharpVoxSpeaker_GetPitchOffsetHz(&_speaker));
        KS("LipRounding",    SharpVoxSpeaker_GetLipRounding(&_speaker));
        KS("OnsetHardness",  SharpVoxSpeaker_GetOnsetHardness(&_speaker));
        KS("NGain",   SharpVoxSpeaker_GetNGain(&_speaker));
        KS("F4Freq",  SharpVoxSpeaker_GetF4Freq(&_speaker));  KS("F4BW",  SharpVoxSpeaker_GetF4BW(&_speaker));
        KS("F5Freq",  SharpVoxSpeaker_GetF5Freq(&_speaker));  KS("F5BW",  SharpVoxSpeaker_GetF5BW(&_speaker));
        KS("BwGain1", SharpVoxSpeaker_GetBwGain1(&_speaker)); KS("BwGain2", SharpVoxSpeaker_GetBwGain2(&_speaker)); KS("BwGain3", SharpVoxSpeaker_GetBwGain3(&_speaker));
        KS("NasalBase", SharpVoxSpeaker_GetNasalBase(&_speaker)); KS("NasalTarg", SharpVoxSpeaker_GetNasalTarg(&_speaker)); KS("NasalBW", SharpVoxSpeaker_GetNasalBW(&_speaker));
        KS("PitchRange",   SharpVoxSpeaker_GetPitchRange(&_speaker));
        KS("StressGain",   SharpVoxSpeaker_GetStressGain(&_speaker));
        KS("Intonation",   SharpVoxSpeaker_GetIntonation(&_speaker));
        KS("RiseAmt1",      SharpVoxSpeaker_GetRiseAmt1(&_speaker));
        KS("Assertiveness", SharpVoxSpeaker_GetAssertiveness(&_speaker));
        KS("BaselineFall",  SharpVoxSpeaker_GetBaselineFall(&_speaker));
        sb += "\n}";
        js_download_file("voice.json", sb.c_str());
    }

    std::string GetCustomString() {
        VoiceData def;
        VoiceData_Init(&def);
        std::string s = "[:custom";

        auto addI = [&](const char* name, int32_t cur, int32_t defVal) {
            if (cur != defVal) {
                char tmp[64];
                std::snprintf(tmp, sizeof(tmp), " %s %d", name, cur);
                s += tmp;
            }
        };
        auto addF = [&](const char* name, float cur, float defVal) {
            if (cur != defVal) {
                char tmp[80];
                std::snprintf(tmp, sizeof(tmp), " %s %g", name, (double)cur);
                s += tmp;
            }
        };

        addI("pitch",           _speaker.PitchHz,                   (int32_t)def.PitchHz);
        addI("rate",            _speaker.Rate,                      (int32_t)def.Rate);
        addI("voicetype",       SharpVoxSpeaker_GetFemale(&_speaker) ? 1 : 0,       (int32_t)def.VoiceType);
        addF("tract",           SharpVoxSpeaker_GetTractScale(&_speaker),           def.TractScale);
        addI("vgain",           SharpVoxSpeaker_GetVoicingGain(&_speaker),          (int32_t)def.VGain);
        addI("again",           SharpVoxSpeaker_GetAspirationGain(&_speaker),       (int32_t)def.AGain);
        addI("acycle",          SharpVoxSpeaker_GetAspirationCycle(&_speaker),      (int32_t)def.ACycle);
        addI("tremolodepth",    SharpVoxSpeaker_GetTremoloDepth(&_speaker),         (int32_t)def.TremoloDepth);
        addI("tremolorate",     SharpVoxSpeaker_GetTremoloRate(&_speaker),          (int32_t)def.TremoloRate);
        addI("vibratodepth1",   SharpVoxSpeaker_GetVibratoDepth1(&_speaker),        (int32_t)def.VibratoDepth1Raw);
        addI("vibratodepth2",   SharpVoxSpeaker_GetVibratoDepth2(&_speaker),        (int32_t)def.VibratoDepth2Raw);
        addI("vibratofreq",     SharpVoxSpeaker_GetVibratoRate(&_speaker),          (int32_t)def.VibratoFreqRaw);
        addI("jitter",          SharpVoxSpeaker_GetJitter(&_speaker),               (int32_t)def.Jitter);
        addI("shimmer",         SharpVoxSpeaker_GetShimmer(&_speaker),              (int32_t)def.Shimmer);
        addI("diplophonia",     SharpVoxSpeaker_GetDiplophonia(&_speaker),          (int32_t)def.Diplophonia);
        addI("fry",             SharpVoxSpeaker_GetFryAmount(&_speaker),            (int32_t)def.FryAmount);
        addI("subglottal",      SharpVoxSpeaker_GetSubglottalAmt(&_speaker),        (int32_t)def.SubglottalAmt);
        addI("breath",          SharpVoxSpeaker_GetBreathAmt(&_speaker),            (int32_t)def.BreathAmt);
        addI("oq",              SharpVoxSpeaker_GetOpenQuotient(&_speaker),         (int32_t)def.OpenQuotient);
        addI("oqstresslink",    SharpVoxSpeaker_GetOQStressLink(&_speaker),         (int32_t)def.OQStressLink);
        addI("oqf0link",        SharpVoxSpeaker_GetOQF0Link(&_speaker),             (int32_t)def.OQF0Link);
        addI("larynx",          SharpVoxSpeaker_GetLarynxOffset(&_speaker),         (int32_t)def.LarynxOffset);
        addI("pharyngeal",      SharpVoxSpeaker_GetPharyngealAmt(&_speaker),        (int32_t)def.PharyngealAmt);
        addI("pitchoffset",     SharpVoxSpeaker_GetPitchOffsetHz(&_speaker),        (int32_t)def.PitchOffsetHz);
        addI("liprounding",     SharpVoxSpeaker_GetLipRounding(&_speaker),          (int32_t)def.LipRounding);
        addI("onset",           SharpVoxSpeaker_GetOnsetHardness(&_speaker),        (int32_t)def.OnsetHardness);
        addI("f4freq",          SharpVoxSpeaker_GetF4Freq(&_speaker),               (int32_t)def.F4Freq);
        addI("f4bw",            SharpVoxSpeaker_GetF4BW(&_speaker),                 (int32_t)def.F4BW);
        addI("f5freq",          SharpVoxSpeaker_GetF5Freq(&_speaker),               (int32_t)def.F5Freq);
        addI("f5bw",            SharpVoxSpeaker_GetF5BW(&_speaker),                 (int32_t)def.F5BW);
        addI("nasalbase",       SharpVoxSpeaker_GetNasalBase(&_speaker),            (int32_t)def.NasalBase);
        addI("nasaltarg",       SharpVoxSpeaker_GetNasalTarg(&_speaker),            (int32_t)def.NasalTarg);
        addI("nasalbw",         SharpVoxSpeaker_GetNasalBW(&_speaker),              (int32_t)def.NasalBW);
        addI("ngain",           SharpVoxSpeaker_GetNGain(&_speaker),                (int32_t)def.NGain);
        addI("bwgain1",         SharpVoxSpeaker_GetBwGain1(&_speaker),              (int32_t)def.BwGain1);
        addI("bwgain2",         SharpVoxSpeaker_GetBwGain2(&_speaker),              (int32_t)def.BwGain2);
        addI("bwgain3",         SharpVoxSpeaker_GetBwGain3(&_speaker),              (int32_t)def.BwGain3);
        addI("pitchrange",      SharpVoxSpeaker_GetPitchRange(&_speaker),           (int32_t)def.PitchRange);
        addI("stressgain",      SharpVoxSpeaker_GetStressGain(&_speaker),           (int32_t)def.StressGain);
        addI("intonation",      SharpVoxSpeaker_GetIntonation(&_speaker),           (int32_t)def.Intonation);
        addI("riseamt1",        SharpVoxSpeaker_GetRiseAmt1(&_speaker),             (int32_t)def.RiseAmt1);
        addI("assertiveness",   SharpVoxSpeaker_GetAssertiveness(&_speaker),        (int32_t)(((int64_t)def.Assertiveness * 100) >> 16));
        addI("baselinefall",    SharpVoxSpeaker_GetBaselineFall(&_speaker),         (int32_t)def.BaselineFall);
        addI("uptalk",          SharpVoxSpeaker_GetUptalkAmt(&_speaker),            (int32_t)def.UptalkAmt);
        addI("stressearly",     SharpVoxSpeaker_GetStressEarly(&_speaker),          (int32_t)def.StressEarly);
        addI("breakstrength",   SharpVoxSpeaker_GetBreakStrength(&_speaker),        (int32_t)def.BreakStrength);
        addI("emphasisboost",   SharpVoxSpeaker_GetEmphasisBoost(&_speaker),        (int32_t)def.EmphasisBoost);
        addI("vocalconfidence", SharpVoxSpeaker_GetVocalConfidence(&_speaker),      (int32_t)def.VocalConfidence);

        s += "]";
        return s;
    }

    void HandleImport(const std::string& json) {
        if (json.empty()) return;
        try {
            auto getInt = [&](const char* key, int def) -> int {
                std::string pat = std::string("\"") + key + "\":";
                auto pos = json.find(pat);
                if (pos == std::string::npos) return def;
                pos += pat.size();
                while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
                try { return (int)std::stod(json.substr(pos)); } catch (...) { return def; }
            };
            auto getFloat = [&](const char* key, float def) -> float {
                std::string pat = std::string("\"") + key + "\":";
                auto pos = json.find(pat);
                if (pos == std::string::npos) return def;
                pos += pat.size();
                while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
                try { return std::stof(json.substr(pos)); } catch (...) { return def; }
            };

            _speaker.Rate    = (int32_t)getInt("Rate",    _speaker.Rate);
            _speaker.PitchHz = (int32_t)getInt("PitchHz", _speaker.PitchHz);
            SharpVoxSpeaker_SetTractScale(&_speaker, getFloat("TractScale", SharpVoxSpeaker_GetTractScale(&_speaker)));
            SharpVoxSpeaker_SetFemale(&_speaker, getInt("VoiceType", 0) != 0);
            SharpVoxSpeaker_SetVoicingGain(&_speaker, getInt("VoicingGain",     SharpVoxSpeaker_GetVoicingGain(&_speaker)));
            SharpVoxSpeaker_SetAspirationGain(&_speaker, getInt("AspirationGain",  SharpVoxSpeaker_GetAspirationGain(&_speaker)));
            SharpVoxSpeaker_SetAspirationCycle(&_speaker, getInt("AspirationCycle", SharpVoxSpeaker_GetAspirationCycle(&_speaker)));
            SharpVoxSpeaker_SetTremoloDepth(&_speaker, getInt("TremoloDepth", 0));
            SharpVoxSpeaker_SetTremoloRate(&_speaker, getInt("TremoloRate", 0));
            SharpVoxSpeaker_SetVibratoDepth(&_speaker, getInt("VibratoDepth", 14));
            SharpVoxSpeaker_SetVibratoDepth2(&_speaker, getInt("VibratoDepth2", SharpVoxSpeaker_GetVibratoDepth2(&_speaker)));
            SharpVoxSpeaker_SetVibratoRate(&_speaker, getInt("VibratoRate", 65));
            SharpVoxSpeaker_SetJitter(&_speaker, getInt("Jitter", 0));
            SharpVoxSpeaker_SetShimmer(&_speaker, getInt("Shimmer", 0));
            SharpVoxSpeaker_SetDiplophonia(&_speaker, getInt("Diplophonia", 0));
            SharpVoxSpeaker_SetFryAmount(&_speaker, getInt("FryAmount", 0));
            SharpVoxSpeaker_SetSubglottalAmt(&_speaker, getInt("SubglottalAmt", 0));
            SharpVoxSpeaker_SetBreathAmt(&_speaker, getInt("BreathAmt", 0));
            SharpVoxSpeaker_SetIdentityProfile(&_speaker, getInt("IdentityProfile", 0));
            SharpVoxSpeaker_SetOpenQuotient(&_speaker, getInt("OpenQuotient", 50));
            SharpVoxSpeaker_SetOQStressLink(&_speaker, getInt("OQStressLink", 0));
            SharpVoxSpeaker_SetOQF0Link(&_speaker, getInt("OQF0Link", 0));
            SharpVoxSpeaker_SetLarynxOffset(&_speaker, getInt("LarynxOffset", 0));
            SharpVoxSpeaker_SetPharyngealAmt(&_speaker, getInt("PharyngealAmt", 0));
            SharpVoxSpeaker_SetPitchOffsetHz(&_speaker, getInt("PitchOffsetHz", 0));
            SharpVoxSpeaker_SetLipRounding(&_speaker, getInt("LipRounding", 0));
            SharpVoxSpeaker_SetOnsetHardness(&_speaker, getInt("OnsetHardness", 50));
            SharpVoxSpeaker_SetNGain(&_speaker, getInt("NGain",  SharpVoxSpeaker_GetNGain(&_speaker)));
            SharpVoxSpeaker_SetF4Freq(&_speaker, getInt("F4Freq", SharpVoxSpeaker_GetF4Freq(&_speaker))); SharpVoxSpeaker_SetF4BW(&_speaker, getInt("F4BW", SharpVoxSpeaker_GetF4BW(&_speaker)));
            SharpVoxSpeaker_SetF5Freq(&_speaker, getInt("F5Freq", SharpVoxSpeaker_GetF5Freq(&_speaker))); SharpVoxSpeaker_SetF5BW(&_speaker, getInt("F5BW", SharpVoxSpeaker_GetF5BW(&_speaker)));
            SharpVoxSpeaker_SetBwGain1(&_speaker, getInt("BwGain1", SharpVoxSpeaker_GetBwGain1(&_speaker)));
            SharpVoxSpeaker_SetBwGain2(&_speaker, getInt("BwGain2", SharpVoxSpeaker_GetBwGain2(&_speaker)));
            SharpVoxSpeaker_SetBwGain3(&_speaker, getInt("BwGain3", SharpVoxSpeaker_GetBwGain3(&_speaker)));
            SharpVoxSpeaker_SetNasalBase(&_speaker, getInt("NasalBase", SharpVoxSpeaker_GetNasalBase(&_speaker)));
            SharpVoxSpeaker_SetNasalTarg(&_speaker, getInt("NasalTarg", SharpVoxSpeaker_GetNasalTarg(&_speaker)));
            SharpVoxSpeaker_SetNasalBW(&_speaker, getInt("NasalBW", SharpVoxSpeaker_GetNasalBW(&_speaker)));
            SharpVoxSpeaker_SetPitchRange(&_speaker, getInt("PitchRange",   SharpVoxSpeaker_GetPitchRange(&_speaker)));
            SharpVoxSpeaker_SetStressGain(&_speaker, getInt("StressGain",   SharpVoxSpeaker_GetStressGain(&_speaker)));
            SharpVoxSpeaker_SetIntonation(&_speaker, getInt("Intonation",   SharpVoxSpeaker_GetIntonation(&_speaker)));
            SharpVoxSpeaker_SetRiseAmt1(&_speaker, getInt("RiseAmt1",       SharpVoxSpeaker_GetRiseAmt1(&_speaker)));
            SharpVoxSpeaker_SetAssertiveness(&_speaker, getInt("Assertiveness", SharpVoxSpeaker_GetAssertiveness(&_speaker)));
            SharpVoxSpeaker_SetBaselineFall(&_speaker, getInt("BaselineFall", SharpVoxSpeaker_GetBaselineFall(&_speaker)));

            syncAllParamsToUi();
            js_update_status("preset imported");
        } catch (...) {
            js_update_status("import error");
        }
    }

    std::string ConvertUst(const std::string& /*text*/, const std::string& /*language*/,
                           int /*offset*/, const std::string& /*bank*/) {
        return "{\"klattsch\":\"\",\"diagnostics\":\"UST conversion is not available in the C++ build\"}";
    }

    std::string PhonemizeWords(const std::string& words) {
        std::string out, word;
        size_t      pos = 0;
        while(pos <= words.size()) {
            size_t nl = words.find('\n', pos);
            if(nl == std::string::npos) nl = words.size();
            word = words.substr(pos, nl - pos);
            if(!word.empty()) {
                const std::vector<std::string> ph = PhonemizeWordList(&_speaker, word);
                for(size_t i = 0; i < ph.size(); i++) {
                    if(i) out += ' ';
                    out += ph[i];
                }
            }
            out += '\n';
            pos = nl + 1;
        }
        return out;
    }

private:
    SharpVoxSpeakerState _speaker;
    int   _sampleRate   = 24000;
    float _outputVolume = 1.0f;
    bool  _klattschMode = false;

    std::string _codesJson;
    std::string _timesJson;
    std::vector<std::string> _phonCodes;

    void prepareEngine() {
        _speaker.SampleRate = _sampleRate;
        SharpVoxSpeaker_ApplyVoiceInPlace(&_speaker);
    }

    std::string buildSynText(const std::string& text) {
        if (!_klattschMode) return text;
        char buf[256];
        std::snprintf(buf, sizeof(buf), "b%.0f r%.0f v%.2f w%.1f h%.2f t%.2f g%.2f",
            (double)_speaker.KlBaseF0, (double)_speaker.KlRate,
            (double)SharpVoxSpeaker_VibratoDepthToKlattschHz(&_speaker), (double)SharpVoxSpeaker_GetVibratoRate(&_speaker) / 10.0,
            (double)_speaker.KlAsp, (double)_speaker.KlTilt, (double)_speaker.KlEffort);
        return std::string("[:klattsch on] ") + buf + " " + text + " [:klattsch off]";
    }

    void buildPhonemeJson(const SharpVoxSpeaker_PhonemeEvent* events, int32_t count) {
        _phonCodes.clear();
        _codesJson = "[";
        _timesJson = "[";
        bool first = true;

        for (int32_t i = 0; i < count; i++) {
            const auto& e = events[i];
            if (e.Phoneme == _SIL_) continue;
            const char* name = phonemeName(e.Phoneme);
            if (!name) continue;

            if (!first) { _codesJson += ','; _timesJson += ','; }
            first = false;

            _phonCodes.push_back(name);
            _codesJson += jsonStr(name);

            char timeBuf[32];
            std::snprintf(timeBuf, sizeof(timeBuf), "%g", (double)e.TimeSeconds);
            _timesJson += timeBuf;
        }

        _codesJson += ']';
        _timesJson += ']';
    }

    void applyVoiceData(const VoiceData& v) {
        SharpVoxSpeaker_SetPreset(&_speaker, SharpVoxSpeaker_kCustom);
        _speaker.Rate    = v.Rate;
        _speaker.PitchHz = v.PitchHz;
        SharpVoxSpeaker_SetFemale(&_speaker, v.VoiceType == 1);
        SharpVoxSpeaker_SetTractScale(&_speaker, v.TractScale);
        SharpVoxSpeaker_SetVoicingGain(&_speaker, v.VGain);
        SharpVoxSpeaker_SetAspirationGain(&_speaker, v.AGain);
        SharpVoxSpeaker_SetAspirationCycle(&_speaker, v.ACycle);
        SharpVoxSpeaker_SetTremoloDepth(&_speaker, v.TremoloDepth);
        SharpVoxSpeaker_SetTremoloRate(&_speaker, v.TremoloRate);
        SharpVoxSpeaker_SetVibratoDepth1(&_speaker, v.VibratoDepth1Raw);
        SharpVoxSpeaker_SetVibratoDepth2(&_speaker, v.VibratoDepth2Raw);
        SharpVoxSpeaker_SetVibratoRate(&_speaker, v.VibratoFreqRaw);
        SharpVoxSpeaker_SetJitter(&_speaker, v.Jitter);
        SharpVoxSpeaker_SetShimmer(&_speaker, v.Shimmer);
        SharpVoxSpeaker_SetDiplophonia(&_speaker, v.Diplophonia);
        SharpVoxSpeaker_SetFryAmount(&_speaker, v.FryAmount);
        SharpVoxSpeaker_SetSubglottalAmt(&_speaker, v.SubglottalAmt);
        SharpVoxSpeaker_SetBreathAmt(&_speaker, v.BreathAmt);
        SharpVoxSpeaker_SetIdentityProfile(&_speaker, v.IdentityProfile);
        SharpVoxSpeaker_SetOpenQuotient(&_speaker, v.OpenQuotient);
        SharpVoxSpeaker_SetOQStressLink(&_speaker, v.OQStressLink);
        SharpVoxSpeaker_SetOQF0Link(&_speaker, v.OQF0Link);
        SharpVoxSpeaker_SetLarynxOffset(&_speaker, v.LarynxOffset);
        SharpVoxSpeaker_SetPharyngealAmt(&_speaker, v.PharyngealAmt);
        SharpVoxSpeaker_SetPitchOffsetHz(&_speaker, v.PitchOffsetHz);
        SharpVoxSpeaker_SetLipRounding(&_speaker, v.LipRounding);
        SharpVoxSpeaker_SetOnsetHardness(&_speaker, v.OnsetHardness);
        SharpVoxSpeaker_SetNGain(&_speaker, v.NGain);
        SharpVoxSpeaker_SetF4Freq(&_speaker, v.F4Freq);
        SharpVoxSpeaker_SetF4BW(&_speaker, v.F4BW);
        SharpVoxSpeaker_SetF5Freq(&_speaker, v.F5Freq);
        SharpVoxSpeaker_SetF5BW(&_speaker, v.F5BW);
        SharpVoxSpeaker_SetBwGain1(&_speaker, v.BwGain1);
        SharpVoxSpeaker_SetBwGain2(&_speaker, v.BwGain2);
        SharpVoxSpeaker_SetBwGain3(&_speaker, v.BwGain3);
        SharpVoxSpeaker_SetNasalBase(&_speaker, v.NasalBase);
        SharpVoxSpeaker_SetNasalTarg(&_speaker, v.NasalTarg);
        SharpVoxSpeaker_SetNasalBW(&_speaker, v.NasalBW);
        SharpVoxSpeaker_SetPitchRange(&_speaker, v.PitchRange);
        SharpVoxSpeaker_SetStressGain(&_speaker, v.StressGain);
        SharpVoxSpeaker_SetIntonation(&_speaker, v.Intonation);
        SharpVoxSpeaker_SetRiseAmt(&_speaker, v.RiseAmt);
        SharpVoxSpeaker_SetFallAmt(&_speaker, v.FallAmt);
        SharpVoxSpeaker_SetRiseAmt1(&_speaker, v.RiseAmt1);
        SharpVoxSpeaker_SetAssertiveness(&_speaker, (int32_t)(((int64_t)v.Assertiveness * 100) >> 16));
        SharpVoxSpeaker_SetBaselineFall(&_speaker, v.BaselineFall);
        SharpVoxSpeaker_SetUptalkAmt(&_speaker, v.UptalkAmt);
        SharpVoxSpeaker_SetStressEarly(&_speaker, v.StressEarly);
        SharpVoxSpeaker_SetBreakStrength(&_speaker, v.BreakStrength);
        SharpVoxSpeaker_SetEmphasisBoost(&_speaker, v.EmphasisBoost);
        SharpVoxSpeaker_SetVocalConfidence(&_speaker, v.VocalConfidence);
    }

    void syncAllParamsToUi() {
        std::string sb = "{";
        bool first = true;
        auto KS = [&](const char* k, int v) {
            if (!first) sb += ','; first = false;
            char tmp[64];
            std::snprintf(tmp, sizeof(tmp), "\"%s\":%d", k, v);
            sb += tmp;
        };
        auto KF = [&](const char* k, float v) {
            if (!first) sb += ','; first = false;
            char tmp[80];
            std::snprintf(tmp, sizeof(tmp), "\"%s\":%g", k, (double)v);
            sb += tmp;
        };
        KS("Rate",    _speaker.Rate);
        KS("PitchHz", _speaker.PitchHz);
        KF("TractScale", SharpVoxSpeaker_GetTractScale(&_speaker));
        KS("VoiceType", SharpVoxSpeaker_GetFemale(&_speaker) ? 1 : 0);
        KS("VGain",  SharpVoxSpeaker_GetVoicingGain(&_speaker));
        KS("AGain",  SharpVoxSpeaker_GetAspirationGain(&_speaker));
        KS("ACycle", SharpVoxSpeaker_GetAspirationCycle(&_speaker));
        KS("TremoloDepth", SharpVoxSpeaker_GetTremoloDepth(&_speaker));
        KS("TremoloRate",  SharpVoxSpeaker_GetTremoloRate(&_speaker));
        KS("VibratoDepth", SharpVoxSpeaker_GetVibratoDepth1(&_speaker));
        KS("VibratoDepth2",SharpVoxSpeaker_GetVibratoDepth2(&_speaker));
        KS("VibratoRate",  SharpVoxSpeaker_GetVibratoRate(&_speaker));
        KS("Jitter",       SharpVoxSpeaker_GetJitter(&_speaker));
        KS("Shimmer",      SharpVoxSpeaker_GetShimmer(&_speaker));
        KS("Diplophonia",  SharpVoxSpeaker_GetDiplophonia(&_speaker));
        KS("FryAmount",    SharpVoxSpeaker_GetFryAmount(&_speaker));
        KS("SubglottalAmt",SharpVoxSpeaker_GetSubglottalAmt(&_speaker));
        KS("BreathAmt",    SharpVoxSpeaker_GetBreathAmt(&_speaker));
        KS("IdentityProfile", SharpVoxSpeaker_GetIdentityProfile(&_speaker));
        KS("OpenQuotient", SharpVoxSpeaker_GetOpenQuotient(&_speaker));
        KS("OQStressLink", SharpVoxSpeaker_GetOQStressLink(&_speaker));
        KS("OQF0Link",     SharpVoxSpeaker_GetOQF0Link(&_speaker));
        KS("LarynxOffset", SharpVoxSpeaker_GetLarynxOffset(&_speaker));
        KS("PharyngealAmt",SharpVoxSpeaker_GetPharyngealAmt(&_speaker));
        KS("PitchOffsetHz",SharpVoxSpeaker_GetPitchOffsetHz(&_speaker));
        KS("LipRounding",  SharpVoxSpeaker_GetLipRounding(&_speaker));
        KS("OnsetHardness",SharpVoxSpeaker_GetOnsetHardness(&_speaker));
        KS("NGain",   SharpVoxSpeaker_GetNGain(&_speaker));
        KS("F4Freq",  SharpVoxSpeaker_GetF4Freq(&_speaker));  KS("F4BW",  SharpVoxSpeaker_GetF4BW(&_speaker));
        KS("F5Freq",  SharpVoxSpeaker_GetF5Freq(&_speaker));  KS("F5BW",  SharpVoxSpeaker_GetF5BW(&_speaker));
        KS("BwGain1", SharpVoxSpeaker_GetBwGain1(&_speaker)); KS("BwGain2", SharpVoxSpeaker_GetBwGain2(&_speaker)); KS("BwGain3", SharpVoxSpeaker_GetBwGain3(&_speaker));
        KS("NasalBase", SharpVoxSpeaker_GetNasalBase(&_speaker)); KS("NasalTarg", SharpVoxSpeaker_GetNasalTarg(&_speaker)); KS("NasalBW", SharpVoxSpeaker_GetNasalBW(&_speaker));
        KS("PitchRange",   SharpVoxSpeaker_GetPitchRange(&_speaker));
        KS("StressGain",   SharpVoxSpeaker_GetStressGain(&_speaker));
        KS("Intonation",   SharpVoxSpeaker_GetIntonation(&_speaker));
        KS("RiseAmt1",      SharpVoxSpeaker_GetRiseAmt1(&_speaker));
        KS("Assertiveness", SharpVoxSpeaker_GetAssertiveness(&_speaker));
        KS("BaselineFall",  SharpVoxSpeaker_GetBaselineFall(&_speaker));
        KS("UptalkAmt",     SharpVoxSpeaker_GetUptalkAmt(&_speaker));
        KS("StressEarly",   SharpVoxSpeaker_GetStressEarly(&_speaker));
        KS("BreakStrength", SharpVoxSpeaker_GetBreakStrength(&_speaker));
        KS("EmphasisBoost", SharpVoxSpeaker_GetEmphasisBoost(&_speaker));
        KS("VocalConfidence", SharpVoxSpeaker_GetVocalConfidence(&_speaker));
        KF("klBaseF0",  _speaker.KlBaseF0);
        KF("klRate",    _speaker.KlRate);
        KF("klAsp",     _speaker.KlAsp);
        KF("klTilt",    _speaker.KlTilt);
        KF("klEffort",  _speaker.KlEffort);
        KF("OutputVolume", _outputVolume);
        KS("sampleRate",   _sampleRate);
        sb += '}';
        js_update_all_params(sb.c_str());
    }
};

//  Embind bindings 

EMSCRIPTEN_BINDINGS(sharpvox_interop) {
    class_<SharpVoxInterop>("SharpVoxInterop")
        .constructor()
        .function("Initialize",      &SharpVoxInterop::Initialize)
        .function("SetMode",         &SharpVoxInterop::SetMode)
        .function("UpdateParam",     &SharpVoxInterop::UpdateParam)
        .function("Speak",           &SharpVoxInterop::Speak)
        .function("AuditionPhoneme", &SharpVoxInterop::AuditionPhoneme)
        .function("StopBtn",         &SharpVoxInterop::StopBtn)
        .function("DownloadWav",     &SharpVoxInterop::DownloadWav)
        .function("OnPresetChange",  &SharpVoxInterop::OnPresetChange)
        .function("ExportPreset",    &SharpVoxInterop::ExportPreset)
        .function("GetCustomString", &SharpVoxInterop::GetCustomString)
        .function("HandleImport",    &SharpVoxInterop::HandleImport)
        .function("ConvertUst",      &SharpVoxInterop::ConvertUst)
        .function("PhonemizeWords",  &SharpVoxInterop::PhonemizeWords)
        .function("ExportVideo",     &SharpVoxInterop::ExportVideo)
        .function("RenderBuffer",    &SharpVoxInterop::RenderBuffer)
        ;
}
