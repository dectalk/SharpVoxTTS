// SharpVox desktop GUI: RmlUi on the GLFW/GL3 backend, miniaudio output
#include <RmlUi/Core.h>
#include <RmlUi_Backend.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#include "../lib/SharpVox.h"
#include "VoicePresets.h"

#define MINIAUDIO_IMPLEMENTATION
#include "vendor/miniaudio.h"

using namespace SharpVox;

static void UseExecutableDirectory() {
	char path[4096];
#ifdef _WIN32
	DWORD n = GetModuleFileNameA(NULL, path, sizeof(path));
	if(n == 0 || n >= sizeof(path)) {
		return;
	}
#elif defined(__linux__)
	ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if(n <= 0) {
		return;
	}
	path[n] = 0;
#else
	return;
#endif
	char* slash = std::strrchr(path, '/');
#ifdef _WIN32
	char* backslash = std::strrchr(path, '\\');
	if(!slash || (backslash && backslash > slash)) {
		slash = backslash;
	}
#endif
	if(!slash) {
		return;
	}
	*slash = 0;
#ifdef _WIN32
	SetCurrentDirectoryA(path);
#else
	chdir(path);
#endif
}

static int volume = 50;

// audio
ma_device_config config;
ma_device device;
ma_mutex speaking;

typedef struct buffer {
        std::vector<short> buffer;
	unsigned int seek;
} buffer_t;

std::vector<buffer_t> buffers;

static ma_uint64 total_samples = 0;

void data_callback(ma_device* dev, void* out, const void* in, ma_uint32 frame){
	unsigned int seek = 0;
	memset(out, 0, frame * 2);
	ma_mutex_lock(&speaking);
	while(frame > 0 && buffers.size() > 0){
		unsigned int bsz = buffers[0].buffer.size() - buffers[0].seek;
		unsigned int sz = bsz > frame ? frame : bsz;

		short* dst = ((short*)out) + seek;
		const short* src = buffers[0].buffer.data() + buffers[0].seek;

		for(unsigned int i = 0; i < sz; i++){
			int sample = (int)src[i] * volume / 100;

			// clamp to avoid overflow wraparound turning into garbage noise
			if(sample > 32767) sample = 32767;
			else if(sample < -32768) sample = -32768;

			dst[i] = (short)sample;
		}

		buffers[0].seek += sz;
		frame -= sz;
		seek += sz;

		if((buffers[0].buffer.size() - buffers[0].seek) == 0){
			buffers.erase(buffers.begin());
		}
	}
        total_samples += seek;
	ma_mutex_unlock(&speaking);
}

double playback_time(unsigned int sr){
	ma_mutex_lock(&speaking);
	ma_uint64 n = total_samples;
	ma_mutex_unlock(&speaking);
	return (double)n / sr;
}

void forceStop() {
    // force it to stop
    ma_mutex_lock(&speaking);
	if(buffers.size() > 0){
		while(buffers.size() > 0){
			buffers.erase(buffers.begin());
		}
	}
	ma_mutex_unlock(&speaking);
  total_samples = 0;
}

static bool is_speaking() {
    ma_mutex_lock(&speaking);
    bool active = buffers.size() > 0;
    ma_mutex_unlock(&speaking);
    return active;
}

constexpr int kSampleRate = 44100;

// display name, preset name passed to VoicePresets
const char* const kVoices[][2] = {
    {"Paul", "paul"}, {"Harry", "harry"}, {"Frank", "frank"}, {"Dennis", "dennis"},
    {"Betty", "betty"}, {"Ursula", "ursula"}, {"Rita", "rita"}, {"Wendy", "wendy"},
    {"Kit", "kit"}, {"Val", "val"}, {"Chris", "chris"}, {"Pirate", "pirate"}, {"Dan", "dan"},
};

struct Settings {
	std::string voice  = "paul";
	int	    rate   = 180;
	int	    volume = 80;
	bool	    follow = true;
	bool	    scroll = true;
} settings;

// timelines filled by the synthesis thread, read by the frame loop
std::mutex		 timelineLock;
std::vector<float>	 wordTimes;
std::vector<PhonemeEvent> phonemes;

std::thread	  worker;
std::atomic<int>  generation{0};
std::atomic<bool> synthesizing{false};

// built on first use, not as a global: its constructor loads the Japanese dictionary into
// a static in another file, which a later static initializer would wipe
SharpVoxSpeaker& Speaker() {
	static SharpVoxSpeaker speaker;
	return speaker;
}

Rml::ElementDocument* doc = nullptr;
bool		      talking = false;
int		      shownWord = -1;
std::vector<std::pair<int, int>> words;

struct ChunkCtx {
	int gen;
};

void OnChunk(SharpVoxSpeaker*, const int16_t* buf, int32_t len, const PhonemeEvent* ev, int32_t evCount,
	     const FormantEvent*, int32_t, void* user) {
	// a stop or a newer request makes this run stale, its audio is dropped
	if(((ChunkCtx*)user)->gen != generation.load()) {
		return;
	}
	{
		std::lock_guard<std::mutex> g(timelineLock);
		for(int32_t i = 0; i < evCount; i++) {
			if(ev[i].IsWordStart) {
				wordTimes.push_back(ev[i].TimeSeconds);
			}
			phonemes.push_back(ev[i]);
		}
	}
	std::vector<short> chunk;
	chunk.insert(chunk.end(), buf, buf + len);
	buffer_t buf1;
	buf1.buffer = std::move(chunk);
	buf1.seek = 0;

	ma_mutex_lock(&speaking);
	buffers.push_back(std::move(buf1));
	ma_mutex_unlock(&speaking);
}

void JoinWorker() {
	if(worker.joinable()) {
		worker.join();
	}
}

// words are split on whitespace, the same way SharpVoxGTK splits them
bool IsSpace(const std::string& s, size_t i, size_t& width) {
	unsigned char c = (unsigned char)s[i];
	width		= 1;
	if(c == ' ' || c == '\t' || c == '\n' || c == '\r') {
		return true;
	}
	if(s.compare(i, 3, "\xe3\x80\x80") == 0) {
		width = 3;
		return true;
	}
	return false;
}

// word ranges in characters (code points), the unit the textarea selection uses
std::vector<std::pair<int, int>> SplitWords(const std::string& text) {
	std::vector<std::pair<int, int>> out;
	size_t i = 0, w = 1;
	int    ch = 0, start = -1;
	while(i < text.size()) {
		bool space = IsSpace(text, i, w);
		if(space && start >= 0) {
			out.push_back({start, ch});
			start = -1;
		} else if(!space && start < 0) {
			start = ch;
		}
		// step one UTF-8 code point
		unsigned char c = (unsigned char)text[i];
		i += space ? w : (c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
		ch++;
	}
	if(start >= 0) {
		out.push_back({start, ch});
	}
	return out;
}

Rml::Element* El(const char* id) {
	return doc->GetElementById(id);
}

// mouth shapes from SharpVoxGTK, indexed by phoneme id 0-66
const char* const kVisemes[] = {
    "ax_i_ii", "ax_i_ii", "e", "a_aa_uh", "ax_i_ii", "ax_i_ii", "ax_i_ii", "a_aa_uh",            // IY-AH
    "a_aa_uh", "a_aa_uh", "w_oo_uu_u", "w_oo_uu_u", "ei", "a_aa_uh", "o", "a_aa_uh",           // AA-AW
    "o", "w_oo_uu_u", "ax_i_ii", "ax_i_ii", "ax_i_ii", "ax_i_ii", "ax_i_ii", "sil",            // OW-SIL
    "p_b_m", "n_k_g_ng_y_r", "n_k_g_ng_y_r", "w_oo_uu_u", "n_k_g_ng_y_r", "n_k_g_ng_y_r", "l", // M-L
    "l", "l", "l", "n_k_g_ng_y_r", "f_v", "f_v", "th_dh", "th_dh",                              // RX-DH
    "t_d_s_z", "t_d_s_z", "sh_zh_ch_jh", "sh_zh_ch_jh", "n_k_g_ng_y_r", "p_b_m", "p_b_m",      // S-B
    "t_d_s_z", "t_d_s_z", "n_k_g_ng_y_r", "n_k_g_ng_y_r", "sh_zh_ch_jh", "sh_zh_ch_jh",        // T-JH
    "t_d_s_z", "t_d_s_z", "n_k_g_ng_y_r", "t_d_s_z", "a_aa_uh", "ei", "o", "a_aa_uh", "o",      // TX-OWX
    "w_oo_uu_u", "a_aa_uh", "ax_i_ii", "w_oo_uu_u", "ax_i_ii", "w_oo_uu_u",                    // YUX, JP_A-JP_O
};
// Portuguese block PT_AA..PT_KH
const char* const kPortugueseVisemes[] = {
    "a_aa_uh", "e", "e", "ax_i_ii", "o", "o", "w_oo_uu_u", "a_aa_uh", "ax_i_ii",
    "w_oo_uu_u", "a_aa_uh", "e", "ax_i_ii", "o", "w_oo_uu_u", "ax_i_ii", "w_oo_uu_u",
    "t_d_s_z", "n_k_g_ng_y_r",
};
static_assert(sizeof(kVisemes) / sizeof(kVisemes[0]) == 67, "one viseme per phoneme 0-66");
static_assert(sizeof(kPortugueseVisemes) / sizeof(kPortugueseVisemes[0]) == _PT_KH_ - _PT_AA_ + 1, "PT block");

const char* Viseme(int16_t id) {
	if(id >= 0 && id < 67) {
		return kVisemes[id];
	}
	if(id >= _PT_AA_ && id <= _PT_KH_) {
		return kPortugueseVisemes[id - _PT_AA_];
	}
	return "sil";
}

int16_t shownPhon = -1;

void ShowPhoneme(int16_t id) {
	if(id == shownPhon) {
		return;
	}
	shownPhon	 = id;
	const char* name = SharpVoxSpeaker::PhonemeName(id);
	El("phoneme")->SetInnerRML(name ? name : "SIL");
	El("viseme")->SetAttribute("src", std::string("visemes/") + Viseme(id) + ".tga");
}

Rml::ElementFormControlTextArea* Input() {
	return rmlui_dynamic_cast<Rml::ElementFormControlTextArea*>(El("input"));
}

// the spoken word is shown as the textarea selection, so wrapping is the editor's own.
void Track(bool on) {
	Rml::ElementFormControlTextArea* in = Input();
	if(on) {
		in->Focus();
		in->SetDisabled(true);
	} else {
		in->SetDisabled(false);
		in->Focus();
		int end = shownWord >= 0 && shownWord < (int)words.size() ? words[shownWord].second : 0;
		in->SetSelectionRange(end, end);
	}
}

void Mark(int word) {
	Rml::ElementFormControlTextArea* in   = Input();
	bool				 have = word >= 0 && word < (int)words.size();
	float				 top  = in->GetScrollTop();
	if(have && settings.follow) {
		in->SetSelectionRange(words[word].first, words[word].second);
	} else {
		int c = have ? words[word].first : 0;
		in->SetSelectionRange(c, c);
	}
	// setting the selection scrolls to it, put the view back when autoscroll is off
	if(!settings.scroll) {
		in->SetScrollTop(top);
	}
}

void Stop() {
	generation++;
	forceStop();
	JoinWorker();
	if(talking) {
		Track(false);
	}
	talking  = false;
	shownWord = -1;
	El("status")->SetInnerRML("Status<br/>Idle");
	ShowPhoneme(_SIL_);
}

void Speak() {
	Stop();
	std::string text = Input()->GetValue();
	if(text.find_first_not_of(" \t\r\n") == std::string::npos) {
		return;
	}
	{
		std::lock_guard<std::mutex> g(timelineLock);
		wordTimes.clear();
		phonemes.clear();
	}
	words = SplitWords(text);
	Track(true);
	Mark(-1);
	El("status")->SetInnerRML("Status<br/>Speaking");
	VoiceData v;
	SharpVoxSpeaker& speaker = Speaker();
	speaker.SampleRate	 = kSampleRate;
	speaker.Rate		 = settings.rate;
	speaker.ApplyVoiceInPlace();
	if(VoicePresets::TryGet(settings.voice, v)) {
		v.Rate = settings.rate;
		speaker.ApplyVoiceData(v);
	}
	int gen	     = generation.load();
	talking     = true;
	synthesizing = true;
	worker	     = std::thread([text, gen]() {
		      ChunkCtx ctx{gen};
		      Speaker().SpeakWithEvents(text, OnChunk, &ctx);
		      synthesizing = false;
	      });
}

// last entry at or before t, -1 before the first
template<typename T, typename F> int Before(const std::vector<T>& v, double t, F time) {
	auto it = std::upper_bound(v.begin(), v.end(), t, [&](double x, const T& e) { return x < time(e); });
	return (int)(it - v.begin()) - 1;
}

void Tick() {
	if(!talking) {
		return;
	}
	double t = playback_time(kSampleRate);
	int    word, ph;
	int16_t phon = _SIL_;
	{
		std::lock_guard<std::mutex> g(timelineLock);
		word = Before(wordTimes, t, [](float x) { return (double)x; });
		ph   = Before(phonemes, t, [](const PhonemeEvent& e) { return (double)e.TimeSeconds; });
		if(ph >= 0) phon = phonemes[ph].Phoneme;
	}
	if(!synthesizing && !is_speaking()) {
		Stop();
		return;
	}
	ShowPhoneme(phon);

	if(word != shownWord) {
		shownWord = word;
		Mark(word);
	}
}

class Listener : public Rml::EventListener {
public:
	void ProcessEvent(Rml::Event& ev) override {
		Rml::Element* t	 = ev.GetCurrentElement();
		const std::string& id = t->GetId();
		if(id == "speak") {
			Speak();
		} else if(id == "stop") {
			Stop();
		} else if(id == "rate") {
			settings.rate = ev.GetParameter<int>("value", settings.rate);
			El("rate-value")->SetInnerRML(std::to_string(settings.rate) + " WPM");
		} else if(id == "volume") {
			settings.volume = ev.GetParameter<int>("value", settings.volume);
			volume = settings.volume;
			El("volume-value")->SetInnerRML(std::to_string(settings.volume) + "%");
		} else if(id == "follow") {
			settings.follow = t->HasAttribute("checked");
			if(talking) {
				Mark(shownWord);
			}
		} else if(id == "scroll") {
			settings.scroll = t->HasAttribute("checked");
		} else if(id == "voice") {
			settings.voice = ev.GetParameter<Rml::String>("value", settings.voice);
		}
	}
} listener;

bool KeyDown(Rml::Context*, Rml::Input::KeyIdentifier key, int mods, float, bool priority) {
	if(!priority) {
		return true;
	}
	if(key == Rml::Input::KI_RETURN && (mods & Rml::Input::KM_CTRL)) {
		Speak();
		return false;
	}
	if(key == Rml::Input::KI_ESCAPE) {
		Stop();
		return false;
	}
	return true;
}

void LoadFonts() {
	Rml::LoadFontFace("assets/JetBrainsMono-Regular.ttf");
	// japanese text falls back to Droid Sans Japanese
	Rml::LoadFontFace("assets/DroidSansJapanese.ttf", true);
}

int main(int, char**) {
	UseExecutableDirectory();

	const int width = 1280, height = 720;
	if(!Backend::Initialize("SharpVox", width, height, false)) {
		fprintf(stderr, "could not open a window\n");
		return 1;
	}
	Rml::SetSystemInterface(Backend::GetSystemInterface());
	Rml::SetRenderInterface(Backend::GetRenderInterface());
	Rml::Initialise();
	Rml::Context* context = Rml::CreateContext("main", Rml::Vector2i(width, height));
	if(!context) {
		fprintf(stderr, "could not create the UI context\n");
		Rml::Shutdown();
		Backend::Shutdown();
		return 1;
	}
	LoadFonts();
	doc = context->LoadDocument("assets/sharpvox.rml");
	if(!doc) {
		fprintf(stderr, "could not load assets/sharpvox.rml\n");
		Rml::Shutdown();
		Backend::Shutdown();
		return 1;
	}
	// audio setup
	config = ma_device_config_init(ma_device_type_playback);
	config.playback.format = ma_format_s16;
	config.playback.channels = 1;
	config.sampleRate = 44100;
	config.dataCallback = data_callback;

	if(ma_device_init(NULL, &config, &device) != MA_SUCCESS || ma_device_start(&device) != MA_SUCCESS){
	    fprintf(stderr, "your sound is broken\n");
		return 1;
	}
	ma_mutex_init(&speaking);

	volume = settings.volume;

	auto* voice = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(El("voice"));
	for(const auto& v : kVoices) {
		voice->Add(v[0], v[1]);
	}
	voice->SetValue(settings.voice);
	El("speak")->AddEventListener(Rml::EventId::Click, &listener);
	El("stop")->AddEventListener(Rml::EventId::Click, &listener);
	for(const char* id : {"rate", "volume", "follow", "scroll", "voice"}) {
		El(id)->AddEventListener(Rml::EventId::Change, &listener);
	}
	doc->Show();

	while(Backend::ProcessEvents(context, &KeyDown)) {
		Tick();
		context->Update();
		Backend::BeginFrame();
		context->Render();
		Backend::PresentFrame();
	}

	generation++;
	forceStop();
	JoinWorker();
	Rml::Shutdown();
	Backend::Shutdown();
	return 0;
}
