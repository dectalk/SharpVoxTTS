#include "../include/SynthData.h"

#include <string.h>

void PitchState_Init(PitchState* p) {
    memset(p, 0, sizeof(*p));
}
