#ifndef SHARPVOX_FRAME_H
#define SHARPVOX_FRAME_H

// Windows builds lack M_PI
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Frame {
	int16_t Av;
	int16_t Af;
	int16_t F0;
	int16_t F1;
	int16_t F2;
	int16_t F3;
	int16_t A2;
	int16_t A3;
	int16_t A4;
	int16_t A5;
	int16_t A6;
	int16_t FNZ;
	int16_t AB;
	int16_t Bw1;
	int16_t Bw2;
	int16_t Bw3;
	int16_t PhonEdge;
	int16_t Phon;
	int64_t Marker;

	// Klattsch parameters
	uint8_t Aspiration;
	uint8_t Tilt;
	uint8_t Effort;
	uint8_t VibDepth;
	uint8_t VibRate;
	uint8_t TremDepth;
	uint8_t TremRate;
	uint16_t Drive; // subglottal pressure, percent of a full breath
	uint16_t DriveRef; // pressure the pitch was planned at, same units
	uint8_t Singing; // 1 for TextCommands singing and Klattsch frames
} Frame;

// Zeroes every field, Drive and DriveRef start at a full breath
void Frame_Init(Frame* f);
// Converts Hz to log-domain pitch code to allow integer formant arithmetic.
int16_t Frame_HzToPitch(int16_t hz);
int16_t Frame_PitchToHz(int16_t pitch);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_FRAME_H
