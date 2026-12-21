#include "sharpvox_wrapper.h"
#include "TtsEngine.h"
#include "AssetArchive.h"
#include "LibraryData.h"
#include "VoicePresets.h"
#include <cstring>
#include <memory>
#include "VoiceData.h"

static std::unique_ptr<TtsEngineState> s_engine;

extern "C" {

void sharpvox_init(void) {
    if (s_engine) return;

    VoiceData voice;
    VoiceData_Init(&voice);
    Asset dict = Asset_Find("english.dict");
    s_engine.reset(new TtsEngineState);
    TtsEngine_Init(s_engine.get(), &voice, dict.data, dict.size, LibraryData_FindSymbol, 22050);
}

namespace {
    struct SpeakCtx {
        sharpvox_buffer_cb cb;
        void* userdata;
        int phon;
        int32_t sample_pos;
    };
}

void sharpvox_speak(const char* text, sharpvox_buffer_cb on_buffer, void* userdata) {
    if (!s_engine) sharpvox_init();

    SpeakCtx ctx;
    ctx.cb = on_buffer;
    ctx.userdata = userdata;
    ctx.phon = -1;
    ctx.sample_pos = 0;

    TtsEngine_SpeakWithEvents(
        s_engine.get(), text, strlen(text),
        [](const int16_t* buf, int32_t len,
           const TtsEngine_PhonemeEvent* ev, int32_t n,
           const TtsEngine_FormantEvent*, int32_t, void* ud) {
            auto* c = static_cast<SpeakCtx*>(ud);
            // report the phoneme sounding at the start of this chunk
            float t0 = (float)c->sample_pos / 22050.0f;
            int phon = c->phon;
            for (int32_t i = 0; i < n && ev[i].TimeSeconds <= t0; i++) phon = ev[i].Phoneme;
            c->cb(buf, len, phon, c->userdata);
            if (n > 0) c->phon = ev[n - 1].Phoneme;
            c->sample_pos += len;
            return true;
        },
        &ctx
    );
}

void sharpvox_terminate(void) {
    if (s_engine) TtsEngine_Free(s_engine.get());
    s_engine.reset();
}

}
