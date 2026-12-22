#include "../include/Frame.h"

#include <math.h>
#include <string.h>

void Frame_Init(Frame* f) {
    memset(f, 0, sizeof(*f));
    f->Drive	= 100;
    f->DriveRef = 100;
}

int16_t Frame_HzToPitch(int16_t hz) {
    const int32_t ratioK = 2621;
    int32_t	      fk, freq;
    if(hz <= 0) {
        return 0;
    }
    if(hz < 50) {
        freq = hz << 4;
        fk   = 0x0;
    } else if(hz < 100) {
        freq = hz << 3;
        fk   = 0x100;
    } else if(hz < 200) {
        freq = hz << 2;
        fk   = 0x200;
    } else if(hz < 400) {
        freq = hz << 1;
        fk   = 0x300;
    } else if(hz < 800) {
        freq = hz;
        fk   = 0x400;
    } else if(hz < 1600) {
        freq = hz >> 1;
        fk   = 0x500;
    } else if(hz < 3200) {
        freq = hz >> 2;
        fk   = 0x600;
    } else {
        freq = hz >> 3;
        fk   = 0x700;
    }

    int32_t ratio = ((freq - 400) * ratioK) >> 11;
    if(ratio < 0) {
        ratio = 0;
    }
    if(ratio > 511) {
        ratio = 511;
    }
    // Runtime LogarithmBase2Table replacement: floor(256*log2(1 + ratio/512))
    int32_t logv = (int32_t)(256.0 * log(1.0 + (ratio / 512.0)) / log(2.0));
    return (int16_t)(logv + fk);
}

int16_t Frame_PitchToHz(int16_t pitch) {
    // Runtime OctaveFrequencyTable + ExponentialOf2Table replacement:
    // OctaveFrequencyTable[oct] = 25<<oct, ExponentialOf2Table[i] = round(32768*2^(i/256))
    int32_t oct	 = (pitch & 0xF00) >> 8;
    int32_t frac	 = pitch & 0xFF;
    int32_t baseFreq = 25 << oct;
    int32_t expv = (int32_t)round(32768.0 * pow(2.0, frac / 256.0));
    return (int16_t)((baseFreq * expv) >> 15);
}
