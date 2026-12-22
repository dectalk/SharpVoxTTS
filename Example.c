#include <stdio.h>
#include "platform/lib/SharpVox.h"

typedef struct WavCtx {
	FILE* f;
	int   total;
} WavCtx;

static void w32(FILE* f, int v) {
	fwrite(&v, 4, 1, f);
}

static void w16(FILE* f, short v) {
	fwrite(&v, 2, 1, f);
}

static void on_wav_buffer(SharpVoxSpeakerState* speaker, const int16_t* buf, int32_t len,
			  const SharpVoxSpeaker_PhonemeEvent* events, int32_t count,
			  const SharpVoxSpeaker_FormantEvent* formants, int32_t formantCount, void* ud) {
	WavCtx* c = (WavCtx*)ud;
	(void)speaker;
	(void)events;
	(void)count;
	(void)formants;
	(void)formantCount;
	fwrite(buf, 2, (size_t)len, c->f);
	c->total += len;
}

static void write_wav_streaming(const char* path, SharpVoxSpeakerState* speaker, const char* text) {
	FILE* f	 = fopen(path, "wb");
	int   sr = speaker->SampleRate;

	fwrite("RIFF", 4, 1, f);
	w32(f, 0);
	fwrite("WAVEfmt ", 8, 1, f);
	w32(f, 16);
	w16(f, 1);
	w16(f, 1);
	w32(f, sr);
	w32(f, sr * 2);
	w16(f, 2);
	w16(f, 16);
	fwrite("data", 4, 1, f);
	w32(f, 0);

	WavCtx ctx = {f, 0};
	SharpVoxSpeaker_Speak(speaker, text, on_wav_buffer, &ctx);

	int data = ctx.total * 2;
	fseek(f, 4, SEEK_SET);
	w32(f, 36 + data);
	fseek(f, 40, SEEK_SET);
	w32(f, data);
	fclose(f);
}

static void on_chunk(SharpVoxSpeakerState* speaker, const int16_t* buf, int32_t len,
		     const SharpVoxSpeaker_PhonemeEvent* events, int32_t count,
		     const SharpVoxSpeaker_FormantEvent* formants, int32_t formantCount, void* ud) {
	int* total = (int*)ud;
	(void)speaker;
	(void)buf;
	(void)formants;
	(void)formantCount;
	*total += len;
	for(int32_t i = 0; i < count; i++) {
		printf("  phoneme %d at %.3fs\n", events[i].Phoneme, events[i].TimeSeconds);
	}
}

static void speak_with_phonemes(SharpVoxSpeakerState* speaker, const char* text) {
	int total = 0;
	SharpVoxSpeaker_Speak(speaker, text, on_chunk, &total);
	printf("total samples: %d\n", total);
}

int main(void) {
	SharpVoxSpeakerState speaker;
	SharpVoxSpeaker_Init(&speaker);

	write_wav_streaming("hello.wav", &speaker, "hello world");

	speak_with_phonemes(&speaker, "hello world");

	SharpVoxSpeaker_Free(&speaker);
	return 0;
}
