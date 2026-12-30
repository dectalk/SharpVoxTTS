#include <stdint.h>
#include <stdio.h>

typedef struct WavStreamWriter {
        FILE*   fp;
        int32_t sampleRate;
        int32_t dataBytes;
        int     disposed;
} WavStreamWriter;

#include <string.h>

static void WriteInt16(WavStreamWriter* w, int16_t value) {
	fwrite(&value, sizeof(int16_t), 1, w->fp);
}

static void WriteInt32(WavStreamWriter* w, int32_t value) {
	fwrite(&value, sizeof(int32_t), 1, w->fp);
}

static void WriteBytes(WavStreamWriter* w, const char* data, int32_t count) {
	fwrite(data, 1, (size_t)count, w->fp);
}

static void WriteHeader(WavStreamWriter* w) {
	/* RIFF header */
	WriteBytes(w, "RIFF", 4);
	WriteInt32(w, 0); /* file size - 8 (patched on Dispose) */
	WriteBytes(w, "WAVE", 4);

	/* fmt chunk */
	WriteBytes(w, "fmt ", 4);
	WriteInt32(w, 16); /* chunk size */
	WriteInt16(w, 1);  /* PCM */
	WriteInt16(w, 1);  /* mono */
	WriteInt32(w, w->sampleRate);
	WriteInt32(w, w->sampleRate * 2); /* byte rate */
	WriteInt16(w, 2);		  /* block align */
	WriteInt16(w, 16);		  /* bits per sample */

	/* data chunk */
	WriteBytes(w, "data", 4);
	WriteInt32(w, 0); /* data size (patched on Dispose) */
}

int WavStreamWriter_OpenPath(WavStreamWriter* w, const char* path, int32_t sampleRate) {
	memset(w, 0, sizeof(*w));
	w->sampleRate = sampleRate;
	w->fp	      = fopen(path, "wb");
	if(!w->fp) {
		return 0;
	}
	WriteHeader(w);
	return 1;
}

void WavStreamWriter_Write(WavStreamWriter* w, const int16_t* samples, int32_t count) {
	if(!w || !w->fp || count <= 0) {
		return;
	}
	fwrite(samples, sizeof(int16_t), (size_t)count, w->fp);
	w->dataBytes += count * 2;
}

void WavStreamWriter_Dispose(WavStreamWriter* w) {
	if(!w || w->disposed) {
		return;
	}
	w->disposed = 1;
	if(w->fp) {
		fseek(w->fp, 4, SEEK_SET);
		WriteInt32(w, 36 + w->dataBytes);
		fseek(w->fp, 40, SEEK_SET);
		WriteInt32(w, w->dataBytes);
		fclose(w->fp);
		w->fp = NULL;
	}
}
