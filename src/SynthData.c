#include "../include/SynthData.h"

#include "../include/stb_ds.h"

#include <string.h>

void PitchState_Init(PitchState* p) {
    memset(p, 0, sizeof(*p));
}

void ClausePlan_Init(ClausePlan* plan) {
    memset(plan, 0, sizeof(*plan));
}

void ClausePlan_Free(ClausePlan* plan) {
    arrfree(plan->PhonBuf);
    arrfree(plan->PhonCtrlBuf);
    arrfree(plan->DurBuf);
    arrfree(plan->UserPitchBuf);
    arrfree(plan->UserNoteBuf);
    arrfree(plan->AspirationBuf);
    arrfree(plan->TiltBuf);
    arrfree(plan->EffortBuf);
    arrfree(plan->VibDepthBuf);
    arrfree(plan->VibRateBuf);
    arrfree(plan->TremDepthBuf);
    arrfree(plan->TremRateBuf);
    arrfree(plan->PitchBufFreq);
    arrfree(plan->PitchBufTime);
    arrfree(plan->PitchBufFlags);
    arrfree(plan->PitchBufDuration);
}
