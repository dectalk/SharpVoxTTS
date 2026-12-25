#include <wx/wx.h>
#include <wx/aboutdlg.h>
#include <wx/dcbuffer.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/imagtga.h>
#include <wx/msgdlg.h>
#include <wx/statline.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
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
	total_samples = 0;
	ma_mutex_unlock(&speaking);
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
	{"Paul", "paul"}, {"Dan", "dan"}, {"Beth", "beth"}, {"Chris", "chris"},
	{"Deborah", "deborah"}, {"Jack", "jack"}, {"Jess", "jess"}, {"John", "john"},
	{"Matt", "matt"}, {"Mika", "mika"}, {"Pirate", "pirate"}, {"Reader", "reader"}, {"Robot", "robot"},
	{"Tommy", "tommy"}, {"Whisper", "whisper"},
};

struct Settings {
	std::string voice    = "paul";
	std::string language = "en";
	int	    rate     = 180;
	int	    volume   = 80;
	bool	    follow   = true;
	bool	    scroll   = true;
} settings;

// prefix embedded language command when a language other than English is selected
std::string SpeechText(const std::string& text) {
	if(settings.language == "en") {
		return text;
	}
	return "[:lang " + settings.language + "] " + text;
}

const char* GreetingFor(const std::string& lang) {
	if(lang == "en") return "Hello, my name is KonTalk.";
	if(lang == "es") return "Hola, me llamo KonTalk.";
	if(lang == "pt") return "Ol\xC3\xA1, meu nome \xC3\xA9 KonTalk.";
	if(lang == "ja") return "\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF\xE3\x80\x81\xE7\xA7\x81\xE3\x81\xAE\xE5\x90\x8D\xE5\x89\x8D\xE3\x81\xAF\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x88\xE3\x83\xBC\xE3\x82\xAF\xE3\x81\xA7\xE3\x81\x99\xE3\x80\x82";
	return nullptr;
}

// timelines filled by the synthesis thread, read by the frame loop
std::mutex		timelineLock;
std::vector<float>	wordTimes;
std::vector<SharpVoxSpeaker_PhonemeEvent> phonemes;

std::thread	  worker;
std::atomic<int>  generation{0};
std::atomic<bool> synthesizing{false};

// built on first use, not as a global: its constructor loads the Japanese dictionary into
// a static in another file, which a later static initializer would wipe
SharpVoxSpeakerState& Speaker() {
	static SharpVoxSpeakerState speaker;
	static bool ready = (SharpVoxSpeaker_Init(&speaker), true);
	(void)ready;
	return speaker;
}

// write mono 16-bit PCM WAV at the requested sample rate
struct WavCtx {
	wxFile*  file;
	uint64_t samples;
	bool	 ok;
};

bool WriteWav(const wxString& path, const std::string& text, int sampleRate) {
	SharpVoxSpeakerState& speaker = Speaker();
	speaker.SampleRate	 = sampleRate;
	speaker.Rate		 = settings.rate;
	SharpVoxSpeaker_ApplyVoiceInPlace(&speaker);
	VoiceData v;
	VoiceData_Init(&v);
	if(VoicePresets_TryGet(settings.voice.c_str(), &v)) {
		v.Rate = settings.rate;
		SharpVoxSpeaker_ApplyVoiceData(&speaker, &v);
	}

	wxFile file(path, wxFile::write);
	if(!file.IsOpened()) {
		return false;
	}

	unsigned char header[44] = {};
	memcpy(header, "RIFF", 4);
	memcpy(header + 8, "WAVEfmt ", 8);
	uint32_t fmtSize = 16, fmtTag = 1, channels = 1, sr = (uint32_t)sampleRate;
	uint32_t byteRate = sr * 2, blockAlign = 2, bits = 16, riffSize = 36;
	memcpy(header + 4, &riffSize, 4);
	memcpy(header + 16, &fmtSize, 4);
	memcpy(header + 20, &fmtTag, 2);
	memcpy(header + 22, &channels, 2);
	memcpy(header + 24, &sr, 4);
	memcpy(header + 28, &byteRate, 4);
	memcpy(header + 32, &blockAlign, 2);
	memcpy(header + 34, &bits, 2);
	memcpy(header + 36, "data", 4);

	bool ok = file.Write(header, sizeof(header));
	WavCtx ctx{&file, 0, ok};
	if(ok) {
		SharpVoxSpeaker_Speak(&speaker, text.c_str(), [](SharpVoxSpeakerState*, const int16_t* buf, int32_t len,
				const SharpVoxSpeaker_PhonemeEvent*, int32_t,
				const SharpVoxSpeaker_FormantEvent*, int32_t, void* ud) {
			auto* c = static_cast<WavCtx*>(ud);
			if(!c->ok) {
				return;
			}
			if(len > 0 && !c->file->Write(buf, (size_t)len * 2)) {
				c->ok = false;
				return;
			}
			c->samples += (uint64_t)len;
		}, &ctx);
	}

	if(ctx.ok) {
		uint32_t dataSize = (uint32_t)(ctx.samples * 2);
		riffSize	    = 36 + dataSize;
		if(!file.Seek(4) || !file.Write(&riffSize, 4) || !file.Seek(40) || !file.Write(&dataSize, 4)) {
			ctx.ok = false;
		}
	}
	file.Close();

	speaker.SampleRate = kSampleRate;
	return ctx.ok;
}

bool	talking	  = false;
int	shownWord = -1;
std::vector<std::pair<int, int>> words;

struct ChunkCtx {
	int gen;
};

void OnChunk(SharpVoxSpeakerState*, const int16_t* buf, int32_t len, const SharpVoxSpeaker_PhonemeEvent* ev, int32_t evCount,
	     const SharpVoxSpeaker_FormantEvent*, int32_t, void* user) {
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

// split words on whitespace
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

// mouth shapes indexed by phoneme id 0-66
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
// Spanish block ES_AA..ES_YOD
const char* const kSpanishVisemes[] = {
    "a_aa_uh", "e", "ax_i_ii", "o", "w_oo_uu_u",                                                   // AA EY IY OW UW
    "p_b_m", "p_b_m", "t_d_s_z", "t_d_s_z", "n_k_g_ng_y_r", "n_k_g_ng_y_r",                       // P B T D K G
    "f_v", "f_v", "th_dh", "th_dh", "t_d_s_z", "t_d_s_z",                                         // F V TH DH S Z
    "sh_zh_ch_jh", "sh_zh_ch_jh", "sh_zh_ch_jh", "sh_zh_ch_jh", "n_k_g_ng_y_r",                   // SH ZH CH JH X
    "p_b_m", "n_k_g_ng_y_r", "n_k_g_ng_y_r", "n_k_g_ng_y_r",                                       // M N NY NG
    "l", "l", "n_k_g_ng_y_r", "n_k_g_ng_y_r",                                                     // L LY R RR
    "n_k_g_ng_y_r", "w_oo_uu_u", "p_b_m", "n_k_g_ng_y_r", "n_k_g_ng_y_r",                        // Y W BETA GAMMA YOD
};
static_assert(sizeof(kSpanishVisemes) / sizeof(kSpanishVisemes[0]) == _ES_YOD_ - _ES_AA_ + 1, "ES block");

const char* Viseme(int16_t id) {
	if(id >= 0 && id < 67) {
		return kVisemes[id];
	}
	if(id >= _PT_AA_ && id <= _PT_KH_) {
		return kPortugueseVisemes[id - _PT_AA_];
	}
	if(id >= _ES_AA_ && id <= _ES_YOD_) {
		return kSpanishVisemes[id - _ES_AA_];
	}
	return "sil";
}

static const int kSidebarWidth = 250;

// accent colours
static const wxColour kAccentBlue(0x3f, 0x35, 0xb3);
static const wxColour kStopAccent(kAccentBlue.Blue(), kAccentBlue.Green(), kAccentBlue.Red());

// bundled fonts
static const char* kPrimaryFontFace  = "JetBrains Mono";
static const char* kJapaneseFontFace = "Droid Sans Japanese";

static wxFont FontWithFace(const wxFont& base, const char* face) {
	wxFont font = base;
	if(font.SetFaceName(face)) {
		return font;
	}
	return base;
}

static bool IsJapanese(wxUniChar ch) {
	wxUint32 c = ch.GetValue();
	return (c >= 0x3000 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF) ||
	       (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF66 && c <= 0xFF9F);
}

static bool ContainsJapanese(const wxString& text) {
	for(size_t i = 0; i < text.length(); ++i) {
		if(IsJapanese(text[i])) {
			return true;
		}
	}
	return false;
}

static void SetFontRecursive(wxWindow* window, const wxFont& font) {
	window->SetFont(font);
	for(wxWindow* child : window->GetChildren()) {
		SetFontRecursive(child, font);
	}
}

// wx widgets
wxTextCtrl*	inputBox    = nullptr;
wxStaticText*	statusText  = nullptr;
wxStaticText*	rateText    = nullptr;
wxStaticText*	volumeText  = nullptr;
std::map<std::string, wxBitmap> visemeBitmaps;

wxPanel*	visemeImage = nullptr;
static wxBitmap visemeBmp, visemeScaled;
static wxSize	visemeScaledFor;

static void SetViseme(const wxBitmap& b) {
	visemeBmp    = b;
	visemeScaled = wxBitmap();
	visemeImage->Refresh(false);
}

static void OnVisemePaint(wxPaintEvent&) {
	wxAutoBufferedPaintDC dc(visemeImage);
	dc.SetBackground(wxBrush(visemeImage->GetParent()->GetBackgroundColour()));
	dc.Clear();
	wxSize s = visemeImage->GetClientSize();
	if(!visemeBmp.IsOk() || s.x < 1 || s.y < 1) {
		return;
	}
	if(!visemeScaled.IsOk() || visemeScaledFor != s) {
		double kx = (double)s.x / visemeBmp.GetWidth();
		double ky = (double)s.y / visemeBmp.GetHeight();
		double k  = kx < ky ? kx : ky;
		int    w  = (int)(visemeBmp.GetWidth() * k);
		int    h  = (int)(visemeBmp.GetHeight() * k);
		if(w < 1) w = 1;
		if(h < 1) h = 1;
		visemeScaled	= wxBitmap(visemeBmp.ConvertToImage().Scale(w, h, wxIMAGE_QUALITY_HIGH));
		visemeScaledFor = s;
	}
	dc.DrawBitmap(visemeScaled, (s.x - visemeScaled.GetWidth()) / 2, (s.y - visemeScaled.GetHeight()) / 2, true);
}

int16_t shownPhon = -1;

void ShowPhoneme(int16_t id) {
	if(id == shownPhon) {
		return;
	}
	shownPhon = id;
	if(visemeImage) {
		std::string path = std::string("assets/visemes/") + Viseme(id) + ".tga";
		auto	    it	 = visemeBitmaps.find(path);
		if(it == visemeBitmaps.end()) {
			wxImage img;
			if(img.LoadFile(wxString::FromUTF8(path), wxBITMAP_TYPE_TGA)) {
				it = visemeBitmaps.emplace(path, wxBitmap(img)).first;
			}
		}
		if(it != visemeBitmaps.end()) {
			SetViseme(it->second);
		}
	}
}

wxTextCtrl* Input() {
	return inputBox;
}

// the spoken word is shown as the textarea selection, so wrapping is the editor's own.
void Track(bool on) {
	wxTextCtrl* in = Input();
	if(on) {
		in->SetFocus();
		in->SetEditable(false);
	} else {
		in->SetEditable(true);
		in->SetFocus();
		int end = shownWord >= 0 && shownWord < (int)words.size() ? words[shownWord].second : 0;
		in->SetSelection(end, end);
	}
}

void Mark(int word) {
	wxTextCtrl* in	 = Input();
	bool	    have = word >= 0 && word < (int)words.size();
	long	    top	 = in->GetScrollPos(wxVERTICAL);
	if(have && settings.follow) {
		in->SetSelection(words[word].first, words[word].second);
	} else {
		int c = have ? words[word].first : 0;
		in->SetSelection(c, c);
	}
	// setting the selection scrolls to it, put the view back when autoscroll is off
	if(!settings.scroll) {
		in->SetScrollPos(wxVERTICAL, top);
	}
}

void Stop() {
	generation++;
	forceStop();
	JoinWorker();
	if(talking) {
		Track(false);
	}
	talking	 = false;
	shownWord = -1;
	if(statusText) {
		statusText->SetLabel("Status: Idle");
	}
	ShowPhoneme(_SIL_);
}

void Speak() {
	Stop();
	std::string text = Input()->GetValue().utf8_string();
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
	if(statusText) {
		statusText->SetLabel("Status: Speaking");
	}
	VoiceData		v;
	VoiceData_Init(&v);
	SharpVoxSpeakerState& speaker = Speaker();
	speaker.SampleRate	 = kSampleRate;
	speaker.Rate		 = settings.rate;
	SharpVoxSpeaker_ApplyVoiceInPlace(&speaker);
	if(VoicePresets_TryGet(settings.voice.c_str(), &v)) {
		v.Rate = settings.rate;
		SharpVoxSpeaker_ApplyVoiceData(&speaker, &v);
	}
	int gen	     = generation.load();
	talking	     = true;
	synthesizing = true;
	worker	     = std::thread([speechText = SpeechText(text), gen]() {
		ChunkCtx ctx{gen};
		SharpVoxSpeaker_Speak(&Speaker(), speechText.c_str(), OnChunk, &ctx);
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
		ph   = Before(phonemes, t, [](const SharpVoxSpeaker_PhonemeEvent& e) { return (double)e.TimeSeconds; });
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

enum {
	ID_Export8k = wxID_HIGHEST + 1,
	ID_Export11k,
	ID_Export24k,
	ID_LangEnglish,
	ID_LangJapanese,
	ID_LangPortuguese,
	ID_LangSpanish
};

class MainFrame : public wxFrame {
public:
	MainFrame() : wxFrame(nullptr, wxID_ANY, "SharpVox (KonTalk)", wxDefaultPosition, wxSize(1280, 720)) {
		SetMinSize(wxSize(1000, 600));
		wxFont baseFont = GetFont();
		_primaryFont	= FontWithFace(baseFont, kPrimaryFontFace);
		_japaneseFont	= FontWithFace(baseFont, kJapaneseFontFace);
		auto* main	= new wxPanel(this);
		auto* mainSizer = new wxBoxSizer(wxVERTICAL);
		inputBox	= new wxTextCtrl(main, wxID_ANY, wxString::FromUTF8(GreetingFor("en")), wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE);
		inputBox->SetName("Text to speak");
		inputBox->SetHelpText("Type the text to speak");
		inputBox->Bind(wxEVT_TEXT, [this](wxCommandEvent& ev) {
			if(!_updatingFont) {
				UpdateInputFont();
				if(!_loading) {
					_modified = true;
					UpdateTitle();
				}
			}
			ev.Skip();
		});
		// block editing and selection changes while the word highlight is driving the selection
		inputBox->Bind(wxEVT_LEFT_DOWN, [](wxMouseEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_LEFT_DCLICK, [](wxMouseEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_MIDDLE_DOWN, [](wxMouseEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_RIGHT_DOWN, [](wxMouseEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_MOTION, [](wxMouseEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_KEY_DOWN, [](wxKeyEvent& ev) { if(!talking) ev.Skip(); });
		inputBox->Bind(wxEVT_CONTEXT_MENU, [](wxContextMenuEvent& ev) { if(!talking) ev.Skip(); });
		mainSizer->Add(inputBox, 1, wxEXPAND | wxALL, 8);
		main->SetSizer(mainSizer);

		auto* side	= new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition, wxSize(kSidebarWidth, -1), wxVSCROLL);
		auto* sideSizer = new wxBoxSizer(wxVERTICAL);

		sideSizer->Add(new wxStaticText(side, wxID_ANY, "Voice"), 0, wxALL, 8);
		_voice = new wxChoice(side, wxID_ANY);
		_voice->SetName("Voice");
		_voice->SetHelpText("Select a voice");
		int voiceSel = 0;
		for(size_t i = 0; i < sizeof(kVoices) / sizeof(kVoices[0]); i++) {
			_voice->Append(kVoices[i][0]);
			if(settings.voice == kVoices[i][1]) {
				voiceSel = (int)i;
			}
		}
		_voice->SetSelection(voiceSel);
		sideSizer->Add(_voice, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

		auto* volumeRow = new wxBoxSizer(wxHORIZONTAL);
		volumeRow->Add(new wxStaticText(side, wxID_ANY, "Volume"), 0, wxALIGN_CENTER_VERTICAL);
		volumeText = new wxStaticText(side, wxID_ANY, wxString::Format("%d%%", settings.volume));
		volumeRow->Add(volumeText, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
		sideSizer->Add(volumeRow, 0, wxLEFT | wxRIGHT | wxTOP, 8);
		_volume = new wxSlider(side, wxID_ANY, settings.volume, 0, 150, wxDefaultPosition, wxDefaultSize, wxSL_HORIZONTAL);
		_volume->SetName("Volume");
		_volume->SetHelpText("Set the output volume");
		sideSizer->Add(_volume, 0, wxEXPAND | wxALL, 8);

		_follow = new wxCheckBox(side, wxID_ANY, "Highlight");
		_follow->SetName("Highlight");
		_follow->SetHelpText("Highlight the spoken word");
		_follow->SetValue(settings.follow);
		sideSizer->Add(_follow, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);
		_scroll = new wxCheckBox(side, wxID_ANY, "Autoscroll");
		_scroll->SetName("Autoscroll");
		_scroll->SetHelpText("Scroll the text to the spoken word");
		_scroll->SetValue(settings.scroll);
		sideSizer->Add(_scroll, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

		visemeImage = new wxPanel(side, wxID_ANY, wxDefaultPosition, wxSize(kSidebarWidth, kSidebarWidth), wxFULL_REPAINT_ON_RESIZE);
		visemeImage->SetBackgroundStyle(wxBG_STYLE_PAINT);
		visemeImage->SetMinSize(wxSize(1, 1));
		visemeImage->Bind(wxEVT_PAINT, OnVisemePaint);
		sideSizer->Add(visemeImage, 1, wxEXPAND | wxTOP | wxBOTTOM, 8);

		side->SetSizer(sideSizer);
		side->SetScrollRate(0, 10);

		auto* bottom	= new wxPanel(this);
		auto* bottomSizer = new wxBoxSizer(wxHORIZONTAL);
		auto* speak	  = new wxButton(bottom, wxID_ANY, wxString::FromUTF8("▶"));
		auto* stop	  = new wxButton(bottom, wxID_ANY, wxString::FromUTF8("■"));
		speak->SetBackgroundColour(kAccentBlue);
		speak->SetForegroundColour(*wxWHITE);
		stop->SetBackgroundColour(kStopAccent);
		stop->SetForegroundColour(*wxWHITE);
		speak->SetName("Speak");
		speak->SetHelpText("Speak text (Ctrl+Enter)");
		stop->SetName("Stop");
		stop->SetHelpText("Stop speaking (Escape)");
		bottomSizer->Add(speak, 0, wxALL, 6);
		bottomSizer->Add(stop, 0, wxTOP | wxBOTTOM | wxRIGHT, 6);
		bottomSizer->Add(new wxStaticText(bottom, wxID_ANY, "Speaking Rate"), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12);
		_rate = new wxSlider(bottom, wxID_ANY, settings.rate, 75, 600, wxDefaultPosition, wxSize(200, -1), wxSL_HORIZONTAL);
		_rate->SetName("Speaking rate");
		_rate->SetHelpText("Set the speaking rate in words per minute");
		bottomSizer->Add(_rate, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
		rateText = new wxStaticText(bottom, wxID_ANY, wxString::Format("%d WPM", settings.rate));
		bottomSizer->Add(rateText, 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 6);
		bottom->SetSizer(bottomSizer);

		auto* status	= new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(kSidebarWidth, -1));
		auto* statusSizer = new wxBoxSizer(wxHORIZONTAL);
		statusText	  = new wxStaticText(status, wxID_ANY, "Status: Idle", wxDefaultPosition, wxDefaultSize, wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
		statusText->SetName("Status");
		statusSizer->Add(statusText, 1, wxALIGN_CENTER_VERTICAL | wxALL, 8);
		status->SetSizer(statusSizer);

		// left column holds main area over controls, right column holds sidebar over status
		auto* left = new wxBoxSizer(wxVERTICAL);
		left->Add(main, 1, wxEXPAND);
		left->Add(new wxStaticLine(this), 0, wxEXPAND);
		left->Add(bottom, 0, wxEXPAND);

		auto* right = new wxBoxSizer(wxVERTICAL);
		right->Add(side, 1, wxEXPAND);
		right->Add(new wxStaticLine(this), 0, wxEXPAND);
		right->Add(status, 0, wxEXPAND);
		status->SetMinSize(wxSize(kSidebarWidth, bottom->GetBestSize().GetHeight()));

		auto* root = new wxBoxSizer(wxHORIZONTAL);
		root->Add(left, 1, wxEXPAND);
		root->Add(new wxStaticLine(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLI_VERTICAL), 0, wxEXPAND);
		root->Add(right, 0, wxEXPAND);
		SetSizer(root);

		speak->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { Speak(); });
		stop->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { Stop(); });
		_rate->Bind(wxEVT_SLIDER, [](wxCommandEvent& ev) {
			settings.rate = ev.GetInt();
			rateText->SetLabel(wxString::Format("%d WPM", settings.rate));
		});
		_volume->Bind(wxEVT_SLIDER, [](wxCommandEvent& ev) {
			settings.volume = ev.GetInt();
			volume		= settings.volume;
			volumeText->SetLabel(wxString::Format("%d%%", settings.volume));
		});
		_follow->Bind(wxEVT_CHECKBOX, [](wxCommandEvent& ev) {
			settings.follow = ev.IsChecked();
			if(talking) {
				Mark(shownWord);
			}
		});
		_scroll->Bind(wxEVT_CHECKBOX, [](wxCommandEvent& ev) {
			settings.scroll = ev.IsChecked();
		});
		_voice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
			int sel = _voice->GetSelection();
			if(sel >= 0 && sel < (int)(sizeof(kVoices) / sizeof(kVoices[0]))) {
				settings.voice = kVoices[sel][1];
			}
		});

		Bind(wxEVT_CHAR_HOOK, [](wxKeyEvent& ev) {
			if(ev.GetKeyCode() == WXK_RETURN && (ev.GetModifiers() & wxMOD_CONTROL)) {
				Speak();
				return;
			}
			if(ev.GetKeyCode() == WXK_ESCAPE) {
				Stop();
				return;
			}
			ev.Skip();
		});

		wxMenu* fileMenu = new wxMenu;
		fileMenu->Append(wxID_NEW);
		fileMenu->Append(wxID_OPEN);
		fileMenu->Append(wxID_SAVE);
		fileMenu->Append(wxID_SAVEAS);
		fileMenu->Append(wxID_CLOSE);
		fileMenu->AppendSeparator();
		wxMenu* exportMenu = new wxMenu;
		exportMenu->Append(ID_Export8k, "8 kHz WAV");
		exportMenu->Append(ID_Export11k, "11 kHz WAV");
		exportMenu->Append(ID_Export24k, "24 kHz WAV");
		fileMenu->AppendSubMenu(exportMenu, "Export");

		wxMenu* editMenu = new wxMenu;
		editMenu->Append(wxID_UNDO);
		editMenu->Append(wxID_REDO);
		editMenu->AppendSeparator();
		editMenu->Append(wxID_CUT);
		editMenu->Append(wxID_COPY);
		editMenu->Append(wxID_PASTE);
		editMenu->Append(wxID_DELETE);
		editMenu->Append(wxID_SELECTALL);
		editMenu->AppendSeparator();
		wxMenu* languageMenu = new wxMenu;
		languageMenu->AppendRadioItem(ID_LangEnglish, "English");
		languageMenu->AppendRadioItem(ID_LangJapanese, "Japanese");
		languageMenu->AppendRadioItem(ID_LangPortuguese, "Portuguese");
		languageMenu->AppendRadioItem(ID_LangSpanish, "Spanish");
		languageMenu->Check(ID_LangEnglish, true);
		editMenu->AppendSubMenu(languageMenu, "Language");

		wxMenu* helpMenu = new wxMenu;
		helpMenu->Append(wxID_ABOUT);

		wxMenuBar* menuBar = new wxMenuBar;
		menuBar->Append(fileMenu, "&File");
		menuBar->Append(editMenu, "&Edit");
		menuBar->Append(helpMenu, "&Help");
		SetMenuBar(menuBar);

		Bind(wxEVT_MENU, [this](wxCommandEvent&) { NewDocument(); }, wxID_NEW);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { OpenDocument(); }, wxID_OPEN);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SaveDocument(); }, wxID_SAVE);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SaveDocumentAs(); }, wxID_SAVEAS);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { CloseDocument(); }, wxID_CLOSE);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { ExportWav(8000); }, ID_Export8k);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { ExportWav(11025); }, ID_Export11k);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { ExportWav(24000); }, ID_Export24k);

		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->Undo(); }, wxID_UNDO);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->Redo(); }, wxID_REDO);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->Cut(); }, wxID_CUT);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->Copy(); }, wxID_COPY);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->Paste(); }, wxID_PASTE);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->RemoveSelection(); }, wxID_DELETE);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { if(!talking) inputBox->SelectAll(); }, wxID_SELECTALL);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SelectLanguage("en"); }, ID_LangEnglish);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SelectLanguage("ja"); }, ID_LangJapanese);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SelectLanguage("pt"); }, ID_LangPortuguese);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) { SelectLanguage("es"); }, ID_LangSpanish);
		Bind(wxEVT_MENU, [this](wxCommandEvent&) {
			wxAboutDialogInfo info;
			info.SetName("SharpVox (KonTalk)");
			info.SetDescription("Text-to-speech synthesizer");
			wxAboutBox(info, this);
		}, wxID_ABOUT);

		_timer.SetOwner(this);
		Bind(wxEVT_TIMER, [](wxTimerEvent&) { Tick(); });
		_timer.Start(16);
		ShowPhoneme(_SIL_);
		UpdateTitle();
		SetFontRecursive(this, _primaryFont);
		UpdateInputFont();
		Layout();
	}

	~MainFrame() override {
		_timer.Stop();
		generation++;
		forceStop();
		JoinWorker();
		ma_device_uninit(&device);
	}

private:
	wxChoice*   _voice  = nullptr;
	wxSlider*   _volume = nullptr;
	wxCheckBox* _follow = nullptr;
	wxCheckBox* _scroll = nullptr;
	wxSlider*   _rate   = nullptr;
	wxFont	    _primaryFont;
	wxFont	    _japaneseFont;
	wxTimer     _timer;
	wxString    _currentFile;
	bool	    _modified    = false;
	bool	    _loading     = false;
	bool	    _updatingFont = false;

	void UpdateTitle() {
		wxString name = _currentFile.empty() ? wxString("Untitled") : wxFileName(_currentFile).GetFullName();
		if(_modified) {
			name += " *";
		}
		SetTitle(name + " - SharpVox (KonTalk)");
	}

	void UpdateInputFont() {
		if(!inputBox || _updatingFont) {
			return;
		}
		const wxFont& font = ContainsJapanese(inputBox->GetValue()) ? _japaneseFont : _primaryFont;
		if(inputBox->GetFont().GetFaceName() != font.GetFaceName()) {
			_updatingFont = true;
			inputBox->SetFont(font);
			_updatingFont = false;
		}
	}

	void SetDocumentText(const wxString& text) {
		_loading = true;
		inputBox->ChangeValue(text);
		_loading = false;
		UpdateInputFont();
		_modified = false;
	}

	void SelectLanguage(const std::string& lang) {
		settings.language = lang;
		const char* greeting = GreetingFor(lang);
		if(!greeting) {
			return;
		}
		std::string current = inputBox->GetValue().utf8_string();
		std::string trimmed = current;
		size_t	    first   = trimmed.find_first_not_of(" \t\r\n");
		if(first == std::string::npos) {
			trimmed.clear();
		} else {
			trimmed.erase(trimmed.find_last_not_of(" \t\r\n") + 1);
			trimmed.erase(0, first);
		}
		bool untouched = trimmed.empty() || trimmed == GreetingFor("en") || trimmed == GreetingFor("es") ||
				 trimmed == GreetingFor("pt") || trimmed == GreetingFor("ja");
		if(!untouched || trimmed == greeting) {
			return;
		}
		inputBox->ChangeValue(wxString::FromUTF8(greeting));
		UpdateInputFont();
		_modified = true;
		UpdateTitle();
	}

	bool SaveDocument();
	bool SaveDocumentAs();

	bool ConfirmSave() {
		if(!_modified || (_currentFile.empty() && inputBox->GetValue().empty())) {
			return true;
		}
		wxMessageDialog dlg(this, "Save changes to the current document?", "SharpVox (KonTalk)",
				    wxYES_NO | wxCANCEL | wxICON_QUESTION);
		int		  result = dlg.ShowModal();
		if(result == wxID_CANCEL) {
			return false;
		}
		if(result == wxID_YES) {
			return SaveDocument();
		}
		return true;
	}

	void NewDocument() {
		if(talking) {
			Stop();
		}
		if(!ConfirmSave()) {
			return;
		}
		SetDocumentText("");
		_currentFile.clear();
		UpdateTitle();
		inputBox->SetFocus();
	}

	void OpenDocument() {
		if(talking) {
			Stop();
		}
		if(!ConfirmSave()) {
			return;
		}
		wxFileDialog dlg(this, "Open", "", "", "Text files (*.txt)|*.txt|All files (*.*)|*.*",
				 wxFD_OPEN | wxFD_FILE_MUST_EXIST);
		if(dlg.ShowModal() != wxID_OK) {
			return;
		}
		wxFile file(dlg.GetPath(), wxFile::read);
		wxString text;
		if(!file.IsOpened() || !file.ReadAll(&text, wxConvUTF8)) {
			wxMessageBox("Could not open the file.", "Open", wxOK | wxICON_ERROR, this);
			return;
		}
		SetDocumentText(text);
		_currentFile = dlg.GetPath();
		UpdateTitle();
		inputBox->SetFocus();
	}

	void CloseDocument() {
		if(talking) {
			Stop();
		}
		if(!ConfirmSave()) {
			return;
		}
		SetDocumentText("");
		_currentFile.clear();
		UpdateTitle();
	}

	void ExportWav(int sampleRate) {
		if(talking) {
			Stop();
		}
		std::string text = inputBox->GetValue().utf8_string();
		if(text.find_first_not_of(" \t\r\n") == std::string::npos) {
			wxMessageBox("There is no text to export.", "Export", wxOK | wxICON_INFORMATION, this);
			return;
		}
		wxString  defaultName = _currentFile.empty() ? wxString("speech.wav") : wxFileName(_currentFile).GetName() + ".wav";
		wxFileDialog dlg(this, "Export WAV", "", defaultName, "WAV files (*.wav)|*.wav",
				 wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
		if(dlg.ShowModal() != wxID_OK) {
			return;
		}
		wxString path = dlg.GetPath();
		if(!wxFileName(path).HasExt()) {
			path += ".wav";
		}
		wxBusyCursor busy;
		if(!WriteWav(path, SpeechText(text), sampleRate)) {
			wxMessageBox("Could not export the WAV file.", "Export", wxOK | wxICON_ERROR, this);
		}
		inputBox->SetFocus();
	}
};

bool MainFrame::SaveDocument() {
	if(_currentFile.empty()) {
		return SaveDocumentAs();
	}
	wxFile file(_currentFile, wxFile::write);
	if(!file.IsOpened()) {
		wxMessageBox("Could not save the file.", "Save", wxOK | wxICON_ERROR, this);
		return false;
	}
	wxCharBuffer buf = inputBox->GetValue().utf8_str();
	if(!file.Write(buf.data(), buf.length())) {
		wxMessageBox("Could not save the file.", "Save", wxOK | wxICON_ERROR, this);
		return false;
	}
	file.Close();
	_modified = false;
	UpdateTitle();
	return true;
}

bool MainFrame::SaveDocumentAs() {
	wxString defaultName = _currentFile.empty() ? wxString("untitled.txt") : wxFileName(_currentFile).GetFullName();
	wxFileDialog dlg(this, "Save As", "", defaultName, "Text files (*.txt)|*.txt|All files (*.*)|*.*",
			 wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
	if(dlg.ShowModal() != wxID_OK) {
		return false;
	}
	wxString path = dlg.GetPath();
	if(!wxFileName(path).HasExt()) {
		path += ".txt";
	}
	_currentFile = path;
	return SaveDocument();
}

class App : public wxApp {
public:
	bool OnInit() override {
		UseExecutableDirectory();
		wxFont::AddPrivateFont("assets/JetBrainsMono-Regular.ttf");
		wxFont::AddPrivateFont("assets/DroidSansJapanese.ttf");
#if wxUSE_TGA
		wxImage::AddHandler(new wxTGAHandler);
#endif

		ma_mutex_init(&speaking);

		// audio setup
		config = ma_device_config_init(ma_device_type_playback);
		config.playback.format = ma_format_s16;
		config.playback.channels = 1;
		config.sampleRate = 44100;
		config.dataCallback = data_callback;

		if(ma_device_init(NULL, &config, &device) != MA_SUCCESS || ma_device_start(&device) != MA_SUCCESS) {
			return false;
		}

		volume = settings.volume;

		(new MainFrame())->Show();
		return true;
	}
};

wxIMPLEMENT_APP(App);
