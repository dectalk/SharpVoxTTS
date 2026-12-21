#include "../include/VoicePresets.h"

#include <stdio.h>
#include <string.h>

// ASCII only, matching tolower in the C locale
static char VoicePresets_Lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static int16_t VoicePresets_Clamp(float f, float lo, float hi) {
    if(f < lo) {
        f = lo;
    }
    if(f > hi) {
        f = hi;
    }
    return (int16_t)f;
}

static float VoicePresets_ClampF(float f, float lo, float hi) {
    if(f < lo) {
        return lo;
    }
    if(f > hi) {
        return hi;
    }
    return f;
}

bool VoicePresets_TryGet(const char* name, VoiceData* outVoice) {
    // names longer than any preset match nothing
    char   lower[32];
    size_t n = strlen(name);
    const char* key = "";
    if(n < sizeof(lower)) {
        for(size_t i = 0; i <= n; i++) {
            lower[i] = VoicePresets_Lower(name[i]);
        }
        key = lower;
    }

    if(strcmp(key, "p") == 0 || strcmp(key, "paul") == 0) { // dtk paul
        VoiceData_Init(outVoice);
        return true;
    } else if(strcmp(key, "h") == 0 || strcmp(key, "harry") == 0) {
        key = "matt";
    } else if(strcmp(key, "f") == 0 || strcmp(key, "frank") == 0) {
        key = "john";
    } else if(strcmp(key, "d") == 0 || strcmp(key, "dennis") == 0) {
        key = "jack";
    } else if(strcmp(key, "b") == 0 || strcmp(key, "betty") == 0) {
        key = "beth";
    } else if(strcmp(key, "u") == 0 || strcmp(key, "ursula") == 0) {
        key = "deborah";
    } else if(strcmp(key, "w") == 0 || strcmp(key, "wendy") == 0) {
        key = "whisper";
    } else if(strcmp(key, "r") == 0 || strcmp(key, "rita") == 0) {
        key = "jess";
    } else if(strcmp(key, "k") == 0 || strcmp(key, "kit") == 0) {
        key = "tommy";
    } else if(strcmp(key, "dan") == 0) {
        VoiceData_Init(outVoice);
        outVoice->IdentityProfile = 1;
        outVoice->F4Freq = 3550;
        outVoice->F5Freq = 5500;
        return true;
    } else if(strcmp(key, "v") == 0 || strcmp(key, "val") == 0) {
        VoiceData_Init(outVoice);
        return true;
    }

    if(strcmp(key, "beth") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 162;
        outVoice->PitchHz = 238;
        outVoice->VoiceType = 1;
        outVoice->TractScale = 1.09f;
        outVoice->VGain = 60;
        outVoice->AGain = 30;
        outVoice->ACycle = 192;
        outVoice->NGain = 107;
        outVoice->F4Freq = 4380;
        outVoice->F4BW = 262;
        outVoice->F5Freq = 5500;
        outVoice->F5BW = 300;
        outVoice->BwGain1 = 134;
        outVoice->BwGain2 = 120;
        outVoice->BwGain3 = 105;
        outVoice->NasalBase = 323;
        outVoice->NasalTarg = 405;
        outVoice->NasalBW = 53;
        return true;
    }
    if(strcmp(key, "chris") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 162;
        outVoice->PitchHz = 138;
        outVoice->VoiceType = 0;
        outVoice->TractScale = 0.99f;
        outVoice->VGain = 58;
        outVoice->AGain = 175;
        outVoice->ACycle = 192;
        outVoice->NGain = 103;
        outVoice->F4Freq = 3580;
        outVoice->F4BW = 255;
        outVoice->F5Freq = 4050;
        outVoice->F5BW = 290;
        outVoice->BwGain1 = 148;
        outVoice->BwGain2 = 109;
        outVoice->BwGain3 = 107;
        outVoice->NasalBase = 331;
        outVoice->NasalTarg = 398;
        outVoice->NasalBW = 64;
        return true;
    }
    if(strcmp(key, "deborah") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 148;
        outVoice->PitchHz = 168;
        outVoice->VoiceType = 1;
        outVoice->TractScale = 1.05f;
        outVoice->VGain = 60;
        outVoice->AGain = 200;
        outVoice->ACycle = 192;
        outVoice->NGain = 99;
        outVoice->F4Freq = 4020;
        outVoice->F4BW = 250;
        outVoice->F5Freq = 5300;
        outVoice->F5BW = 300;
        outVoice->BwGain1 = 136;
        outVoice->BwGain2 = 130;
        outVoice->BwGain3 = 100;
        outVoice->NasalBase = 336;
        outVoice->NasalTarg = 395;
        outVoice->NasalBW = 58;
        return true;
    }
    if(strcmp(key, "jack") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 155;
        outVoice->PitchHz = 155;
        outVoice->VoiceType = 0;
        outVoice->TractScale = 1.02f;
        outVoice->VGain = 58;
        outVoice->AGain = 185;
        outVoice->ACycle = 192;
        outVoice->NGain = 101;
        outVoice->F4Freq = 3720;
        outVoice->F4BW = 275;
        outVoice->F5Freq = 4280;
        outVoice->F5BW = 315;
        outVoice->BwGain1 = 126;
        outVoice->BwGain2 = 107;
        outVoice->BwGain3 = 118;
        outVoice->NasalBase = 329;
        outVoice->NasalTarg = 404;
        outVoice->NasalBW = 67;
        return true;
    }
    if(strcmp(key, "jess") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 166;
        outVoice->PitchHz = 218;
        outVoice->VoiceType = 1;
        outVoice->TractScale = 1.07f;
        outVoice->VGain = 60;
        outVoice->AGain = 0;
        outVoice->ACycle = 192;
        outVoice->NGain = 97;
        outVoice->F4Freq = 4460;
        outVoice->F4BW = 270;
        outVoice->F5Freq = 5400;
        outVoice->F5BW = 300;
        outVoice->BwGain1 = 138;
        outVoice->BwGain2 = 120;
        outVoice->BwGain3 = 103;
        outVoice->NasalBase = 321;
        outVoice->NasalTarg = 408;
        outVoice->NasalBW = 50;
        return true;
    }
    if(strcmp(key, "john") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 158;
        outVoice->PitchHz = 121;
        outVoice->VoiceType = 0;
        outVoice->TractScale = 0.96f;
        outVoice->VGain = 60;
        outVoice->AGain = 62;
        outVoice->ACycle = 192;
        outVoice->TremoloDepth = 0;
        outVoice->TremoloRate = 0;
        outVoice->Jitter = 0;
        outVoice->Shimmer = 0;
        outVoice->Diplophonia = 0;
        outVoice->FryAmount = 0;
        outVoice->SubglottalAmt = 0;
        outVoice->BreathAmt = 0;
        outVoice->OpenQuotient = 50;
        outVoice->OQStressLink = 0;
        outVoice->OQF0Link = 0;
        outVoice->LarynxOffset = 0;
        outVoice->PharyngealAmt = 0;
        outVoice->PitchOffsetHz = 0;
        outVoice->LipRounding = 0;
        outVoice->OnsetHardness = 50;
        outVoice->NGain = 100;
        outVoice->F4Freq = 3400;
        outVoice->F4BW = 240;
        outVoice->F5Freq = 3780;
        outVoice->F5BW = 265;
        outVoice->BwGain1 = 136;
        outVoice->BwGain2 = 112;
        outVoice->BwGain3 = 101;
        outVoice->NasalBase = 327;
        outVoice->NasalTarg = 402;
        outVoice->NasalBW = 60;
        return true;
    }
    if(strcmp(key, "matt") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 154;
        outVoice->PitchHz = 86;
        outVoice->VoiceType = 0;
        outVoice->TractScale = 0.92f;
        outVoice->VGain = 60;
        outVoice->AGain = 95;
        outVoice->ACycle = 192;
        outVoice->NGain = 100;
        outVoice->F4Freq = 3150;
        outVoice->F4BW = 200;
        outVoice->F5Freq = 3620;
        outVoice->F5BW = 238;
        outVoice->BwGain1 = 142;
        outVoice->BwGain2 = 111;
        outVoice->BwGain3 = 109;
        outVoice->NasalBase = 326;
        outVoice->NasalTarg = 401;
        outVoice->NasalBW = 70;
        return true;
    }
    if(strcmp(key, "pirate") == 0) {
        VoiceData_Init(outVoice);
        outVoice->PitchHz = 141;
        outVoice->TractScale = 0.944f;
        outVoice->VoiceType = 0;
        outVoice->Rate = 178;
        outVoice->OpenQuotient = 27;
        outVoice->BreathAmt = 18;
        outVoice->Jitter = 38;
        outVoice->Shimmer = 25;
        outVoice->FryAmount = 44;
        outVoice->Diplophonia = 41;
        outVoice->SubglottalAmt = 6;
        outVoice->F4Freq = 3100;
        outVoice->F4BW = 294;
        outVoice->F5Freq = 4600;
        outVoice->F5BW = 300;
        outVoice->BwGain1 = 98;
        outVoice->BwGain2 = 78;
        outVoice->BwGain3 = 95;
        outVoice->NasalBase = 331;
        outVoice->NasalTarg = 421;
        outVoice->NasalBW = 68;
        outVoice->AGain = 260;
        outVoice->NGain = 115;
        outVoice->LarynxOffset = 125;
        outVoice->PharyngealAmt = 0;
        outVoice->LipRounding = -22;
        outVoice->OnsetHardness = 74;
        outVoice->ACycle = 192;
        outVoice->OQStressLink = 0;
        outVoice->OQF0Link = 0;
        outVoice->PitchOffsetHz = 0;
        outVoice->NasalAmt = 0;
        outVoice->VGain = 60;
        return true;
    }
    if(strcmp(key, "tommy") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 164;
        outVoice->PitchHz = 318;
        outVoice->VoiceType = 1;
        outVoice->TractScale = 1.22f;
        outVoice->VGain = 60;
        outVoice->AGain = 160;
        outVoice->ACycle = 192;
        outVoice->NGain = 96;
        outVoice->F4Freq = 4800;
        outVoice->F4BW = 300;
        outVoice->F5Freq = 6200;
        outVoice->F5BW = 400;
        outVoice->BwGain1 = 138;
        outVoice->BwGain2 = 128;
        outVoice->BwGain3 = 109;
        outVoice->NasalBase = 334;
        outVoice->NasalTarg = 404;
        outVoice->NasalBW = 54;
        return true;
    }
    if(strcmp(key, "whisper") == 0) {
        VoiceData_Init(outVoice);
        outVoice->Rate = 148;
        outVoice->PitchHz = 175;
        outVoice->VoiceType = 1;
        outVoice->TractScale = 1.0f;
        outVoice->VGain = 0;
        outVoice->AGain = 420;
        outVoice->ACycle = 16;
        outVoice->NGain = 102;
        outVoice->F4Freq = 4480;
        outVoice->F4BW = 420;
        outVoice->F5Freq = 5100;
        outVoice->F5BW = 450;
        outVoice->BwGain1 = 138;
        outVoice->BwGain2 = 115;
        outVoice->BwGain3 = 111;
        outVoice->NasalBase = 331;
        outVoice->NasalTarg = 403;
        outVoice->NasalBW = 67;
        return true;
    }
    printf("unknown voice: ");
    for(const char* c = name; *c; c++) {
        putchar(VoicePresets_Lower(*c));
    }
    putchar('\n');
    return false;
}

bool VoicePresets_SetParam(VoiceData* v, const char* name, float value) {
    // Ranges chosen to prevent filter instability; generous but not absurd.
    if(strcmp(name, "pitch") == 0 || strcmp(name, "ap") == 0) {
        v->PitchHz = VoicePresets_Clamp(value, 40, 1000);
    } else if(strcmp(name, "rate") == 0) {
        v->Rate = VoicePresets_Clamp(value, 40, 600);
    } else if(strcmp(name, "volume") == 0 || strcmp(name, "vgain") == 0) {
        v->VGain = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "again") == 0) {
        v->AGain = VoicePresets_Clamp(value, 0, 600);
    } else if(strcmp(name, "acycle") == 0) {
        v->ACycle = VoicePresets_Clamp(value, 1, 256);
    } else if(strcmp(name, "tract") == 0 || strcmp(name, "tractscale") == 0) {
        v->TractScale = VoicePresets_ClampF(value, 0.3f, 2.5f);
    } else if(strcmp(name, "pitchrange") == 0) {
        v->PitchRange = VoicePresets_Clamp(value, 0, 500);
    } else if(strcmp(name, "stressgain") == 0) {
        v->StressGain = VoicePresets_Clamp(value, 0, 200);
    } else if(strcmp(name, "voicetype") == 0) {
        v->VoiceType = VoicePresets_Clamp(value, 0, 1);
    } else if(strcmp(name, "tremolodepth") == 0) {
        v->TremoloDepth = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "tremolorate") == 0) {
        v->TremoloRate = VoicePresets_Clamp(value, 0, 200);
    } else if(strcmp(name, "jitter") == 0) {
        v->Jitter = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "shimmer") == 0) {
        v->Shimmer = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "diplophonia") == 0) {
        v->Diplophonia = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "fry") == 0 || strcmp(name, "fryamount") == 0) {
        v->FryAmount = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "subglottal") == 0) {
        v->SubglottalAmt = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "breath") == 0 || strcmp(name, "breathamt") == 0) {
        v->BreathAmt = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "oq") == 0 || strcmp(name, "openquotient") == 0) {
        v->OpenQuotient = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "oqstresslink") == 0) {
        v->OQStressLink = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "oqf0link") == 0) {
        v->OQF0Link = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "larynx") == 0 || strcmp(name, "larynxoffset") == 0) {
        v->LarynxOffset = VoicePresets_Clamp(value, -800, 800);
    } else if(strcmp(name, "pharyngeal") == 0) {
        v->PharyngealAmt = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "pitchoffset") == 0) {
        v->PitchOffsetHz = VoicePresets_Clamp(value, -500, 500);
    } else if(strcmp(name, "liprounding") == 0) {
        v->LipRounding = VoicePresets_Clamp(value, -100, 100);
    } else if(strcmp(name, "onset") == 0 || strcmp(name, "onsethard") == 0) {
        v->OnsetHardness = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "f4freq") == 0) {
        v->F4Freq = VoicePresets_Clamp(value, 100, 7000);
    } else if(strcmp(name, "f4bw") == 0) {
        v->F4BW = VoicePresets_Clamp(value, 10, 3000);
    } else if(strcmp(name, "f5freq") == 0) {
        v->F5Freq = VoicePresets_Clamp(value, 100, 7000);
    } else if(strcmp(name, "f5bw") == 0) {
        v->F5BW = VoicePresets_Clamp(value, 10, 3000);
    } else if(strcmp(name, "nasalbase") == 0) {
        v->NasalBase = VoicePresets_Clamp(value, 100, 800);
    } else if(strcmp(name, "nasaltarg") == 0) {
        v->NasalTarg = VoicePresets_Clamp(value, 100, 800);
    } else if(strcmp(name, "nasalbw") == 0) {
        v->NasalBW = VoicePresets_Clamp(value, 10, 500);
    } else if(strcmp(name, "nasalamt") == 0) {
        v->NasalAmt = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "ngain") == 0) {
        v->NGain = VoicePresets_Clamp(value, 0, 400);
    } else if(strcmp(name, "bwgain1") == 0) {
        v->BwGain1 = VoicePresets_Clamp(value, 0, 400);
    } else if(strcmp(name, "bwgain2") == 0) {
        v->BwGain2 = VoicePresets_Clamp(value, 0, 400);
    } else if(strcmp(name, "bwgain3") == 0) {
        v->BwGain3 = VoicePresets_Clamp(value, 0, 400);
    } else if(strcmp(name, "f2offset") == 0) {
        v->F2_Offset = VoicePresets_Clamp(value, -300, 300);
    } else if(strcmp(name, "locus") == 0) {
        v->Locus = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "chorus") == 0) {
        v->Chorus = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "intonation") == 0) {
        v->Intonation = VoicePresets_Clamp(value, 0, 200);
    } else if(strcmp(name, "riseamt") == 0) {
        v->RiseAmt = VoicePresets_Clamp(value, -200, 200);
    } else if(strcmp(name, "fallamt") == 0) {
        v->FallAmt = VoicePresets_Clamp(value, -200, 200);
    } else if(strcmp(name, "riseamt1") == 0) {
        v->RiseAmt1 = VoicePresets_Clamp(value, -200, 200);
    } else if(strcmp(name, "fallamt1") == 0) {
        v->FallAmt1 = VoicePresets_Clamp(value, -200, 200);
    }
    // percent scale, 100 = 1.0, stored as 16.16 fixed point
    else if(strcmp(name, "assertiveness") == 0) {
        v->Assertiveness = VoicePresets_Clamp(value, 0, 400) * 0x10000 / 100;
    } else if(strcmp(name, "baselinefall") == 0) {
        v->BaselineFall = VoicePresets_Clamp(value, 0, 200);
    } else if(strcmp(name, "uptalk") == 0) {
        v->UptalkAmt = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "stressearly") == 0) {
        v->StressEarly = VoicePresets_Clamp(value, -50, 50);
    } else if(strcmp(name, "breakstrength") == 0) {
        v->BreakStrength = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "emphasisboost") == 0) {
        v->EmphasisBoost = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vocalconfidence") == 0) {
        v->VocalConfidence = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vibratodepth1") == 0) {
        v->VibratoDepth1Raw = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vibratodepth2") == 0) {
        v->VibratoDepth2Raw = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vibratofreq") == 0) {
        v->VibratoFreqRaw = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vibratodepth") == 0) {
        v->VibratoDepth1Raw = v->VibratoDepth2Raw = VoicePresets_Clamp(value, 0, 100);
    } else if(strcmp(name, "vibratorate") == 0) {
        v->VibratoFreqRaw = VoicePresets_Clamp(value, 0, 100);
    }
    // Fujisaki model knobs, amplitudes in log-F0 (neper) units
    else if(strcmp(name, "fujisakiphraseamp") == 0) {
        v->FujisakiPhraseAmpQ16 = (int32_t)(VoicePresets_ClampF(value, 0.0f, 1.0f) * 65536);
    } else if(strcmp(name, "fujisakiprimaryaccentamp") == 0) {
        v->FujisakiPrimaryAccentAmpQ16 = (int32_t)(VoicePresets_ClampF(value, 0.0f, 1.0f) * 65536);
    } else if(strcmp(name, "fujisakiheadaccentamp") == 0) {
        v->FujisakiHeadAccentAmpQ16 = (int32_t)(VoicePresets_ClampF(value, 0.0f, 1.0f) * 65536);
    } else if(strcmp(name, "fujisakisecondaryaccentamp") == 0) {
        v->FujisakiSecondaryAccentAmpQ16 = (int32_t)(VoicePresets_ClampF(value, 0.0f, 1.0f) * 65536);
    } else if(strcmp(name, "fujisakiemphaticaccentamp") == 0) {
        v->FujisakiEmphaticAccentAmpQ16 = (int32_t)(VoicePresets_ClampF(value, 0.0f, 1.0f) * 65536);
    } else if(strcmp(name, "fujisakimonoaccentdur") == 0) {
        v->FujisakiMonoAccentDurScalePct = VoicePresets_Clamp(value, 20, 200);
    } else if(strcmp(name, "fujisakifinaldrop") == 0) {
        v->FujisakiFinalDropPct = VoicePresets_Clamp(value, 0, 50);
    } else
        return false;
    return true;
}
