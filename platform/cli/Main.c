#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define STDIN_FILENO 0
#define isatty _isatty
#else
#include <unistd.h>
#endif

#include "../../include/AssetArchive.h"
#include "../../include/TtsEngine.h"
#include "../../include/VoicePresets.h"
#include "../../include/JapaneseTokenizer.h"
#include "../../include/stb_ds.h"

#include <stdint.h>

typedef struct WavStreamWriter {
        FILE*   fp;
        int32_t sampleRate;
        int32_t dataBytes;
        int     disposed;
} WavStreamWriter;

/* Opens a file for WAV output. Returns 0 on failure. */
int WavStreamWriter_OpenPath(WavStreamWriter* w, const char* path, int32_t sampleRate);

void WavStreamWriter_Write(WavStreamWriter* w, const int16_t* samples, int32_t count);
/* Finalize header */
void WavStreamWriter_Dispose(WavStreamWriter* w);


#define MINIAUDIO_IMPLEMENTATION
#include "../gui/vendor/miniaudio.h"

typedef void (*SinkFn)(const int16_t* samples, int32_t count, void* ctx);

typedef struct buffer {
	short*	     data;
	unsigned int length;
	unsigned int seek;
} buffer_t;

ma_device_config config;
ma_device device;
ma_mutex speaking;
buffer_t* buffers = NULL;

void data_callback(ma_device* dev, void* out, const void* in, ma_uint32 frame) {
	unsigned int seek = 0;
	memset(out, 0, frame * 2);
	ma_mutex_lock(&speaking);
	while(frame > 0 && arrlen(buffers) > 0) {
		unsigned int bsz = buffers[0].length - buffers[0].seek;
		unsigned int sz	 = bsz > frame ? frame : bsz;

		memcpy(((short*)out) + seek, buffers[0].data + buffers[0].seek, sz * 2);

		buffers[0].seek += sz;
		frame -= sz;
		seek += sz;

		if((buffers[0].length - buffers[0].seek) == 0) {
			free(buffers[0].data);
			arrdel(buffers, 0);
		}
	}
	ma_mutex_unlock(&speaking);
}

typedef struct StrBuf {
	char*  data;
	size_t len;
	size_t cap;
} StrBuf;

static int StrBuf_AppendChar(StrBuf* b, char c) {
	if(b->len + 2 > b->cap) {
		size_t ncap = b->cap ? b->cap * 2 : 256;
		char*  p    = (char*)realloc(b->data, ncap);
		if(!p) {
			return 0;
		}
		b->data = p;
		b->cap  = ncap;
	}
	b->data[b->len++] = c;
	b->data[b->len]   = '\0';
	return 1;
}

static int ReadStdinLine(StrBuf* out) {
	int c;
	out->len = 0;
	if(out->data) {
		out->data[0] = '\0';
	}
	while((c = fgetc(stdin)) != EOF) {
		if(c == '\n') {
			return 1;
		}
		if(!StrBuf_AppendChar(out, (char)c)) {
			return 0;
		}
	}
	return out->len > 0;
}

// Returns 0 if the string is empty or whitespace-only after trimming in-place.
static int TrimText(char* text) {
	char*  start = text;
	size_t len;
	while(*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') {
		start++;
	}
	len = strlen(start);
	while(len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t' || start[len - 1] == '\r' || start[len - 1] == '\n')) {
		len--;
	}
	if(len == 0) {
		text[0] = '\0';
		return 0;
	}
	memmove(text, start, len);
	text[len] = '\0';
	return 1;
}

static void ToLowerInPlace(char* s) {
	for(; *s; s++) {
		if(*s >= 'A' && *s <= 'Z') {
			*s = (char)(*s + ('a' - 'A'));
		}
	}
}

static int TryParseInt(const char* s, int32_t* out) {
	char* end;
	long  v;
	if(!s || !*s) {
		return 0;
	}
	errno = 0;
	v     = strtol(s, &end, 10);
	if(end == s || *end != '\0' || errno == ERANGE) {
		return 0;
	}
	*out = (int32_t)v;
	return 1;
}

static int FileExists(const char* path) {
	FILE* f = fopen(path, "rb");
	if(!f) {
		return 0;
	}
	fclose(f);
	return 1;
}

static char* ReadAllText(const char* path) {
	FILE*  f;
	long   sz;
	size_t n;
	char*  s;
	f = fopen(path, "rb");
	if(!f) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	sz = ftell(f);
	rewind(f);
	if(sz <= 0) {
		fclose(f);
		return NULL;
	}
	s = (char*)malloc((size_t)sz + 1);
	if(!s) {
		fclose(f);
		return NULL;
	}
	n    = fread(s, 1, (size_t)sz, f);
	s[n] = '\0';
	fclose(f);
	return s;
}

static void PrintHelp(void) {
	printf("SharpVox (KonTalk)\n");
	printf("Usage: sharpvox [options] [\"text\"]\n");
	printf("\n");
	printf("Options:\n");
	printf("  -o, --output <file>    Output WAV file (plays audio if omitted)\n");
	printf("  -i, --input <file>     Input text file (if text not provided as argument)\n");
	printf("  -r, --rate <value>     Speech rate (default: 160)\n");
	printf("  -s, --samplerate <hz>  Output sample rate, 8000-48000 (default: 24000)\n");
	printf("  -v, --voice <name>     Voice preset name\n");
	printf("  -h, --help             Show this help message\n");
}

typedef struct SpeakCtx {
	SinkFn sink;
	void*  ctx;
} SpeakCtx;

static bool TtsChunkAdapter(const int16_t* buf, int32_t len,
			    const TtsEngine_PhonemeEvent* events, int32_t count,
			    const TtsEngine_FormantEvent* formants, int32_t formantCount,
			    void* ud) {
	SpeakCtx* c = (SpeakCtx*)ud;
	(void)events;
	(void)count;
	(void)formants;
	(void)formantCount;
	c->sink(buf, len, c->ctx);
	return true;
}

typedef struct SpeakAllCtx {
	TtsEngineState* engine;
	int		streamStdin;
	const char*	text;
} SpeakAllCtx;

static void SpeakAll(SpeakAllCtx* in, SinkFn sink, void* ctx) {
	SpeakCtx sc;
	sc.sink = sink;
	sc.ctx  = ctx;
	if(in->streamStdin) {
		StrBuf line;
		line.data = NULL;
		line.len  = 0;
		line.cap  = 0;
		while(ReadStdinLine(&line)) {
			if(!TrimText(line.data)) {
				continue;
			}
			TtsEngine_Speak(in->engine, line.data, strlen(line.data), TtsChunkAdapter, &sc);
		}
		free(line.data);
	} else {
		TtsEngine_Speak(in->engine, in->text, strlen(in->text), TtsChunkAdapter, &sc);
	}
}

typedef struct WavCtx {
	WavStreamWriter* writer;
	int64_t*	 total;
} WavCtx;

static void WavSink(const int16_t* samples, int32_t count, void* ud) {
	WavCtx* c = (WavCtx*)ud;
	WavStreamWriter_Write(c->writer, samples, count);
	*c->total += count;
}

typedef struct PlayCtx {
	int64_t* total;
} PlayCtx;

static void PlaySink(const int16_t* samples, int32_t count, void* ud) {
	PlayCtx* c = (PlayCtx*)ud;
	buffer_t buf;
	if(count <= 0) {
		return;
	}
	buf.data = (short*)malloc((size_t)count * sizeof(short));
	if(!buf.data) {
		return;
	}
	memcpy(buf.data, samples, (size_t)count * sizeof(short));
	buf.length = (unsigned int)count;
	buf.seek   = 0;
	ma_mutex_lock(&speaking);
	arrput(buffers, buf);
	ma_mutex_unlock(&speaking);
	*c->total += count;
}

int main(int argc, char* argv[]) {
	char*	       text = NULL;
	int	       textOwned = 0;
	char*	       outputPath = NULL;
	int	       outputExplicit = 0;
	const char*    inputPath = NULL;
	int32_t	       rate = 160;
	int32_t	       sampleRate = 24000;
	char*	       voicePreset = "baseline";
	int	       streamStdin = 0;
	int	       i;
	int	       positionalCount = 0;
	StrBuf	       positional;
	VoiceData      voice;
	Asset	       dict;
	TtsEngineState* engine;
	SpeakAllCtx    input;
	int64_t	       totalSamples = 0;
	int	       exitCode = 0;

	if(argc == 1 && isatty(STDIN_FILENO)) {
		PrintHelp();
		return 0;
	}

	positional.data = NULL;
	positional.len	= 0;
	positional.cap	= 0;

	// arguments in a unix-ish way
	for(i = 1; i < argc; i++) {
		char* arg = argv[i];
		if(strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0) {
			if(++i < argc) {
				outputPath     = argv[i];
				outputExplicit = 1;
			}
		} else if(strcmp(arg, "-i") == 0 || strcmp(arg, "--input") == 0) {
			if(++i < argc) {
				inputPath = argv[i];
			}
		} else if(strcmp(arg, "-r") == 0 || strcmp(arg, "--rate") == 0) {
			if(++i < argc) {
				int32_t r = 0;
				if(TryParseInt(argv[i], &r)) {
					rate = r;
				}
			}
		} else if(strcmp(arg, "-s") == 0 || strcmp(arg, "--samplerate") == 0) {
			if(++i < argc) {
				int32_t sr = 0;
				if(TryParseInt(argv[i], &sr)) {
					sampleRate = sr;
				}
			}
		} else if(strcmp(arg, "-v") == 0 || strcmp(arg, "--voice") == 0) {
			if(++i < argc) {
				voicePreset = argv[i];
				ToLowerInPlace(voicePreset);
			}
		} else if(strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			PrintHelp();
			return 0;
		} else {
			if(arg[0] != '\0' && arg[0] != '-') {
				if(positionalCount > 0) {
					if(!StrBuf_AppendChar(&positional, ' ')) {
						free(positional.data);
						return 1;
					}
				}
				{
					const char* p = arg;
					while(*p) {
						if(!StrBuf_AppendChar(&positional, *p)) {
							free(positional.data);
							return 1;
						}
						p++;
					}
				}
				positionalCount++;
			}
		}
	}

	// no text or input file, read from stdin pipe
	if(positionalCount > 0) {
		text	 = positional.data;
		textOwned = 1;
	} else {
		free(positional.data);
		if(inputPath && FileExists(inputPath)) {
			text	 = ReadAllText(inputPath);
			textOwned = 1;
		} else if(!isatty(STDIN_FILENO)) {
			streamStdin = 1;
		}
	}

	if(!streamStdin && (!text || !TrimText(text))) {
		PrintHelp();
		if(textOwned) {
			free(text);
		}
		return 0;
	}

	VoiceData_Init(&voice);
	if(strcmp(voicePreset, "baseline") != 0 && !VoicePresets_TryGet(voicePreset, &voice)) {
		if(textOwned) {
			free(text);
		}
		return 1;
	}
	voice.Rate = (int16_t)rate;

	JapaneseTokenizer_Init();

	dict   = Asset_Find("english/words.dict");
	engine = (TtsEngineState*)malloc(sizeof(TtsEngineState));
	if(!engine) {
		fprintf(stderr, "Out of memory\n");
		if(textOwned) {
			free(text);
		}
		return 1;
	}
	TtsEngine_Init(engine, &voice, dict.data, dict.size, sampleRate);

	input.engine	    = engine;
	input.streamStdin = streamStdin;
	input.text	    = text;

	if(!outputExplicit) {
		ma_mutex_init(&speaking);
		config			 = ma_device_config_init(ma_device_type_playback);
		config.playback.format	 = ma_format_s16;
		config.playback.channels = 1;
		config.sampleRate	 = (ma_uint32)sampleRate;
		config.dataCallback	 = data_callback;
		if(ma_device_init(NULL, &config, &device) != MA_SUCCESS) {
			fprintf(stderr, "Audio error: could not open playback device\n");
			ma_mutex_uninit(&speaking);
			exitCode = 1;
		} else if(ma_device_start(&device) != MA_SUCCESS) {
			fprintf(stderr, "Audio error: could not start playback device\n");
			ma_device_uninit(&device);
			ma_mutex_uninit(&speaking);
			exitCode = 1;
		} else {
			PlayCtx ctx;
			ctx.total = &totalSamples;
			SpeakAll(&input, PlaySink, &ctx);
			// Wait for the queued audio to finish playing before exit
			for(;;) {
				int pending;
				ma_mutex_lock(&speaking);
				pending = arrlen(buffers) > 0;
				ma_mutex_unlock(&speaking);
				if(!pending) {
					break;
				}
				ma_sleep(10);
			}
			ma_sleep(100);
			ma_device_uninit(&device);
			ma_mutex_uninit(&speaking);
			printf("Played %.2fs @ %d Hz\n",
			       (double)totalSamples / (double)sampleRate,
			       (int)sampleRate);
		}
	} else {
		const char* path = outputPath;
		if(!path || !*path) {
			path = "out.wav";
		}
		{
			WavStreamWriter writer;
			if(!WavStreamWriter_OpenPath(&writer, path, sampleRate)) {
				fprintf(stderr, "Error saving WAV: could not open %s\n", path);
				exitCode = 1;
			} else {
				WavCtx ctx;
				ctx.writer = &writer;
				ctx.total  = &totalSamples;
				SpeakAll(&input, WavSink, &ctx);
				WavStreamWriter_Dispose(&writer);
				printf("Generated %s (%.2fs @ %d Hz)\n",
				       path,
				       (double)totalSamples / (double)sampleRate,
				       (int)sampleRate);
			}
		}
	}

	TtsEngine_Free(engine);
	free(engine);
	if(textOwned) {
		free(text);
	}
	return exitCode;
}
