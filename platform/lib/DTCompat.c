#include "DTCompat.h"
#include "SharpVox.h"
#include "../../include/VoiceData.h"

#include <stdlib.h>
#include <string.h>

typedef struct DTHandle {
	SharpVoxSpeakerState speaker;

	short* (*callback)(short*, long, int);
	short* (*callback_ex)(DT_HANDLE, short*, long, int);
} DTHandle;

static DT_HANDLE global = NULL;

void TextToSpeechSafeInit(void){
	/* dummy */
}

DT_HANDLE TextToSpeechAllocate(void){
	DTHandle* tts = (DTHandle*)calloc(1, sizeof(DTHandle));
	SharpVoxSpeaker_Init(&tts->speaker);

	return tts;
}

void TextToSpeechFree(DT_HANDLE handle){
	DTHandle* tts = (DTHandle*)handle;
	if(tts == NULL) return;
	SharpVoxSpeaker_Free(&tts->speaker);
	free(tts);
}

/* TODO: phoneme */
static void onBuffer(SharpVoxSpeakerState* speaker, const int16_t* buf, int32_t len,
		     const SharpVoxSpeaker_PhonemeEvent* events, int32_t count,
		     const SharpVoxSpeaker_FormantEvent* formants, int32_t formantCount, void* userdata){
	DTHandle* tts = (DTHandle*)userdata;
	(void)speaker;
	(void)events;
	(void)count;
	(void)formants;
	(void)formantCount;
	if(len <= 0) return;

	if(tts->callback != NULL) tts->callback((short*)buf, len, 0);
	if(tts->callback_ex != NULL) tts->callback_ex(tts, (short*)buf, len, 0);
}

int TextToSpeechStartEx(DT_HANDLE handle, char* input, short* buffer_deprecated, int output_format){
	DTHandle* tts = (DTHandle*)handle;
	(void)buffer_deprecated;
	tts->speaker.SampleRate = output_format == WAVE_FORMAT_1M16 ? 11025 : (output_format == WAVE_FORMAT_08M16 ? 8000 : 22050);
	SharpVoxSpeaker_ApplyVoiceInPlace(&tts->speaker);

	SharpVoxSpeaker_Speak(&tts->speaker, input, onBuffer, tts);

	return ERR_NOERROR;
}

int TextToSpeechInitEx(DT_HANDLE handle, short* (*callback)(short*, long, int), short* (*callback_ex)(DT_HANDLE, short*, long, int), void* user_dict){
	DTHandle* tts = (DTHandle*)handle;
	(void)user_dict;
	tts->callback = callback;
	tts->callback_ex = callback_ex;

	return ERR_NOERROR;
}

int TextToSpeechResetEx(DT_HANDLE handle){
	DTHandle* tts = (DTHandle*)handle;
	VoiceData v;
	VoiceData_Init(&v);
	/* TODO */
	SharpVoxSpeaker_ApplyVoiceData(&tts->speaker, &v);
	return ERR_NOERROR;
}

int TextToSpeechSyncEx(DT_HANDLE tts){
	(void)tts;
	/* dummy */
	return ERR_NOERROR;
}

int TextToSpeechChangeVoiceEx(DT_HANDLE tts, const char* cvoice){
	(void)tts;
	(void)cvoice;
	/* TODO: make mapping, then apply VoicePresets_TryGet(cvoice, ...) with SharpVoxSpeaker_ApplyVoiceData */
	return ERR_ERROR;
}

void TextToSpeechSetRateEx(DT_HANDLE handle, int rate){
	DTHandle* tts = (DTHandle*)handle;
	tts->speaker.Rate = rate;
	SharpVoxSpeaker_ApplyVoiceInPlace(&tts->speaker);
}

int TextToSpeechSetVoiceParamEx(DT_HANDLE tts, const char* cmd, int value){
	(void)tts;
	(void)cmd;
	(void)value;
	/* dummy */
	return ERR_ERROR;
}

short TextToSpeechGetSpdefValueEx(DT_HANDLE tts, int index){
	(void)tts;
	(void)index;
	/* dummy */
	return 0;
}

int TextToSpeechStart(char* input, short* buffer_deprecated, int output_format){
	return TextToSpeechStartEx(global, input, buffer_deprecated, output_format);
}

int TextToSpeechInit(short* (*callback)(short*, long, int), void* user_dict){
	if(global == NULL) global = TextToSpeechAllocate();

	return TextToSpeechInitEx(global, callback, NULL, user_dict);
}

int TextToSpeechReset(void){
	return TextToSpeechResetEx(global);
}

int TextToSpeechSync(void){
	return TextToSpeechSyncEx(global);
}

int TextToSpeechChangeVoice(const char* cvoice){
	return TextToSpeechChangeVoiceEx(global, cvoice);
}

void TextToSpeechSetRate(int rate){
	TextToSpeechSetRateEx(global, rate);
}

int TextToSpeechSetVoiceParam(const char* cmd, int value){
	return TextToSpeechSetVoiceParamEx(global, cmd, value);
}

short TextToSpeechGetSpdefValue(int index){
	return TextToSpeechGetSpdefValueEx(global, index);
}
