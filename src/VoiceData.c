#include "../include/VoiceData.h"

#include <string.h>

void VoiceData_Init(VoiceData* v) {
    memset(v, 0, sizeof(*v));
    v->PitchHz = 122;
    v->TractScale = 1.0f;
    v->PitchRange = 120;
    v->StressGain = 60;
    v->Rate = 160;
    v->VoiceType = 0;
    v->VGain = 65;
    v->AGain = 0;
    v->ACycle = 192;
    v->TremoloDepth = 0;
    v->TremoloRate = 0;
    v->Jitter = 0;
    v->Shimmer = 0;
    v->Diplophonia = 0;
    v->FryAmount = 0;
    v->SubglottalAmt = 0;
    v->IdentityProfile = 0;
    v->BreathAmt = 0;
    v->OpenQuotient = 50;
    v->OQStressLink = 0;
    v->OQF0Link = 0;
    v->LarynxOffset = 0;
    v->PharyngealAmt = 0;
    v->PitchOffsetHz = 0;
    v->LipRounding = 0;
    v->OnsetHardness = 50;
    v->F4Freq = 3300;
    v->F4BW = 260;
    v->F5Freq = 3650;
    v->F5BW = 330;
    v->NasalBase = 330;
    v->NasalTarg = 400;
    v->NasalBW = 60;
    v->Locus = 55;
    v->BwGain1 = 135;
    v->BwGain2 = 110;
    v->BwGain3 = 100;
    v->F2_Offset = 15;
    v->Chorus = 0;
    v->NGain = 100;
    v->SGain = 0;
    v->NasalAmt = 0;
    v->RiseAmt = 29;
    v->FallAmt = -29;
    v->RiseAmt1 = 100;
    v->FallAmt1 = -29;
    v->Assertiveness = 0x10000;
    v->BaselineFall = 18;
    v->StressDurTime = 50;
    v->VibratoDepth1Raw = 14;
    v->VibratoDepth2Raw = 16;
    v->VibratoFreqRaw = 65;
    v->Intonation = 100;
    v->FujisakiPhraseAmpQ16 = (int32_t)(0.057 * 65536);
    v->FujisakiPrimaryAccentAmpQ16 = (int32_t)(0.18 * 65536);
    v->FujisakiHeadAccentAmpQ16 = (int32_t)(0.17 * 65536);
    v->FujisakiSecondaryAccentAmpQ16 = (int32_t)(0.12 * 65536);
    v->FujisakiEmphaticAccentAmpQ16 = (int32_t)(0.30 * 65536);
    v->FujisakiMonoAccentDurScalePct = 100;
    v->FujisakiFinalDropPct = 15;
    v->UptalkAmt = 0;
    v->StressEarly = 0;
    v->BreakStrength = 50;
    v->EmphasisBoost = 0;
    v->VocalConfidence = 0;
}

void VoiceData_InitWhisper(VoiceData* v) {
    VoiceData_Init(v);
    v->PitchHz = 220;
    v->StressGain = 70;
    v->Rate = 140;
    v->VGain = 0;
    v->AGain = 400;
    v->ACycle = 16;
    v->F4Freq = 3500;
    v->F4BW = 300;
    v->F5Freq = 4500;
    v->F5BW = 250;
    v->BwGain1 = 100;
    v->BwGain3 = 50;
    v->NGain = 200;
    v->BaselineFall = 25;
}
