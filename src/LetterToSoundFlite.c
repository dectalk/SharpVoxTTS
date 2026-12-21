/*************************************************************************/
/*                                                                       */
/*                  Language Technologies Institute                      */
/*                     Carnegie Mellon University                        */
/*                        Copyright (c) 1999                             */
/*                        All Rights Reserved.                           */
/*                                                                       */
/*  Permission is hereby granted, free of charge, to use and distribute  */
/*  this software and its documentation without restriction, including   */
/*  without limitation the rights to use, copy, modify, merge, publish,  */
/*  distribute, sublicense, and/or sell copies of this work, and to      */
/*  permit persons to whom this work is furnished to do so, subject to   */
/*  the following conditions:                                            */
/*   1. The code must retain the above copyright notice, this list of    */
/*      conditions and the following disclaimer.                         */
/*   2. Any modifications must be clearly marked as such.                */
/*   3. Original authors' names are not deleted.                         */
/*   4. The authors' names are not used to endorse or promote products   */
/*      derived from this software without specific prior written        */
/*      permission.                                                      */
/*                                                                       */
/*  CARNEGIE MELLON UNIVERSITY AND THE CONTRIBUTORS TO THIS WORK         */
/*  DISCLAIM ALL WARRANTIES WITH REGARD TO THIS SOFTWARE, INCLUDING      */
/*  ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN NO EVENT   */
/*  SHALL CARNEGIE MELLON UNIVERSITY NOR THE CONTRIBUTORS BE LIABLE      */
/*  FOR ANY SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES    */
/*  WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN   */
/*  AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,          */
/*  ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF       */
/*  THIS SOFTWARE.                                                       */
/*                                                                       */
/*************************************************************************/
/*             Author:  Alan W Black (awb@cs.cmu.edu)                    */
/*               Date:  December 1999                                    */
/*************************************************************************/
/*                                                                       */
/*  Letter to sound rule support                                         */
/*                                                                       */
/*************************************************************************/

// Modified for KonTalk from flite v2.2 src/lexicon/cst_lts.c and include/cst_lts.h.
// Changes, all marked below
// only lts_apply and its tree walker are kept, lts_apply_val and new_lts_rules are dropped
// flite's cst_alloc / cst_sprintf / cst_strlen / cst_streq / cst_substr utility layer is replaced by the C library
// lts_apply writes this project's PhonemeDefs ids and a stress array into stb_ds arrays instead of returning a cst_val list of ARPAbet strings
// the rules are read from the flite.lts asset instead of compiled-in tables, with the word normalization and phone mapping KonTalk needs around them

#include "../include/LetterToSoundFlite.h"
#include "../include/AssetArchive.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned short cst_lts_addr;
typedef int cst_lts_phone;
typedef unsigned char  cst_lts_feat;
typedef unsigned char  cst_lts_letter;
typedef unsigned char  cst_lts_model;

/* end of rule value */
#define CST_LTS_EOR 255

typedef struct cst_lts_rules_struct {
    char *name;
    const cst_lts_addr *letter_index;  /* index into model first state */
    const cst_lts_model *models;
    const char * const * phone_table;
    int context_window_size;
    int context_extra_feats;
    const char * const * letter_table;
} cst_lts_rules;

/* Note this is designed to be 6 bytes */
typedef struct cst_lts_rule_struct {
    cst_lts_feat   feat;
    cst_lts_letter val;
    cst_lts_addr   qtrue;
    cst_lts_addr   qfalse;
} cst_lts_rule;

/* Modified for KonTalk, cst_endian.h replaced, the model bytes are little endian */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define CST_BIG_ENDIAN 1
#else
#define CST_BIG_ENDIAN 0
#endif
#define SWAPSHORT(x) ((unsigned short)((((unsigned short)(x) & 0xff) << 8) | (((unsigned short)(x) >> 8) & 0xff)))

// Modified for KonTalk, model loaded from the flite.lts asset
// "FLT1", 27 little-endian u16 first states per letter, NUL-terminated phone
// names ended by an empty name, then the 6-byte tree states to the end
#define LetterToSoundFlite_kLetterCount 27
#define LetterToSoundFlite_kHeaderBytes (4 + LetterToSoundFlite_kLetterCount * 2)
// a state's phone index is one byte, so no tree can reach past 256 phones
#define LetterToSoundFlite_kMaxPhones 256

static cst_lts_rules LetterToSoundFlite_rules;
static cst_lts_addr  LetterToSoundFlite_letterIndex[LetterToSoundFlite_kLetterCount];
static const char*   LetterToSoundFlite_phoneTable[LetterToSoundFlite_kMaxPhones];
static size_t	     LetterToSoundFlite_stateCount;
static bool	     LetterToSoundFlite_initDone;
static bool	     LetterToSoundFlite_enabled = true;

static cst_lts_phone apply_model(cst_lts_letter *vals,
				 cst_lts_addr start,
				 const cst_lts_model *model);
static void LetterToSoundFlite_EmitPhone(const char* symbol, size_t len, uint8_t** outPhons, uint8_t** outStress);

// Modified for KonTalk, emits PhonemeDefs ids into stb_ds arrays, word must be lowercase a-z
static void lts_apply(const char *word,const char *feats,const cst_lts_rules *r,
		      uint8_t **outPhons,uint8_t **outStress)
{
    int pos, index, i;
    cst_lts_letter *fval_buff;
    cst_lts_letter *full_buff;
    cst_lts_phone phone;
    cst_lts_phone *phones = NULL; // Modified for KonTalk, stb_ds, in prediction order
    char hash;
    char zeros[8];

    /* For feature vals for each letter */
    fval_buff = (cst_lts_letter *)calloc((r->context_window_size*2)+
					 r->context_extra_feats, sizeof(cst_lts_letter));
    /* Buffer with added contexts */
    full_buff = (cst_lts_letter *)calloc((r->context_window_size*2)+
					 strlen(word)+1, sizeof(cst_lts_letter)); /* TBD assumes single POS feat */
    if (r->letter_table)
    {
	for (i=0; i<8; i++) zeros[i] = 2;
	sprintf((char *)full_buff,
                    "%.*s%c%s%c%.*s",
		    r->context_window_size-1, zeros,
		    1,
		    word,
		    1,
		    r->context_window_size-1, zeros);
	hash = 1;
    }
    else
    {
	/* Assumes l_letter is a char and context < 8 */
	sprintf((char *)full_buff,
                    "%.*s#%s#%.*s",
		    r->context_window_size-1, "00000000",
		    word,
		    r->context_window_size-1, "00000000");
	hash = '#';
    }

    /* Do the prediction backwards so we don't need to reverse the answer */
    for (pos = r->context_window_size + (int)strlen(word) - 1;
	 full_buff[pos] != hash;
	 pos--)
    {
	/* Fill the features buffer for the predictor */
	sprintf((char *)fval_buff,
                    "%.*s%.*s%s",
		    r->context_window_size,
		    full_buff+pos-r->context_window_size,
		    r->context_window_size,
		    full_buff+pos+1,
		    feats);
	if ((!r->letter_table
	     && ((full_buff[pos] < 'a') || (full_buff[pos] > 'z'))))
	{
	    continue;
	}
	if (r->letter_table)
	    index = full_buff[pos] - 3;
	else
	    index = (full_buff[pos]-'a')%26;
	phone = apply_model(fval_buff,
			    r->letter_index[index],
			    r->models);
	/* delete epsilons */
	if (strcmp("epsilon",r->phone_table[phone]) == 0)
	    continue;
	arrput(phones,phone);
    }

    // Modified for KonTalk, the cst_val list was built by prepending, so emit in reverse, split dual-phones
    for (i = (int)arrlen(phones) - 1; i >= 0; i--)
    {
	const char *name = r->phone_table[phones[i]];
	const char *p = strchr(name,'-');
	if (p != NULL)
	{
	    LetterToSoundFlite_EmitPhone(name,(size_t)(p-name),outPhons,outStress);
	    LetterToSoundFlite_EmitPhone(p+1,strlen(p+1),outPhons,outStress);
	}
	else
	    LetterToSoundFlite_EmitPhone(name,strlen(name),outPhons,outStress);
    }

    arrfree(phones);
    free(full_buff);
    free(fval_buff);
}

static void cst_lts_get_state(cst_lts_rule *state,
			      const cst_lts_model *model,
			      unsigned short n,
			      int rule_size)
{   /* As some OS's require a more elaborate access than a simple lookup */
    memmove(state,&model[n*rule_size],rule_size);
}

static cst_lts_phone apply_model(cst_lts_letter *vals,cst_lts_addr start,
				 const cst_lts_model *model)
{
    /* because some machines (arm/mips) can't deal with addrs not on     */
    /* word boundaries we use a static and copy the rule values each time */
    /* so we know its properly aligned                                    */
    /* Hmm this still might be wrong on some machines that align the      */
    /* structure cst_lts_rules differently                                */
    cst_lts_rule state;
    unsigned short nstate;
    static const int sizeof_cst_lts_rule = 6;

    cst_lts_get_state(&state,model,start,sizeof_cst_lts_rule);
    for ( ;
	 state.feat != CST_LTS_EOR;
	)
    {
	if (vals[state.feat] == state.val)
	    nstate = state.qtrue;
	else
	    nstate = state.qfalse;
	/* This should really happen at compilation time */
	if (CST_BIG_ENDIAN)
	    nstate = SWAPSHORT(nstate);

	cst_lts_get_state(&state,model,nstate,sizeof_cst_lts_rule);
    }

    return (cst_lts_phone)state.val;
}

// KonTalk additions below, not part of flite

// Maps a flite base phone symbol (no stress digit) to a PhonemeDefs id.
static bool LetterToSoundFlite_MapBasePhone(const char* base, size_t len, uint8_t* id) {
    static const struct {
        const char* name;
        uint8_t	    id;
    } kMap[] = {
        {"iy", (uint8_t)_IY_},
        {"ih", (uint8_t)_IH_},
        {"eh", (uint8_t)_EH_},
        {"ae", (uint8_t)_AE_},
        {"ax", (uint8_t)_AX_},
        {"ah", (uint8_t)_AH_},
        {"er", (uint8_t)_ER_},
        {"aa", (uint8_t)_AA_},
        {"ao", (uint8_t)_AO_},
        {"uh", (uint8_t)_UH_},
        {"uw", (uint8_t)_UW_},
        {"ey", (uint8_t)_EY_},
        {"ay", (uint8_t)_AY_},
        {"oy", (uint8_t)_OY_},
        {"aw", (uint8_t)_AW_},
        {"ow", (uint8_t)_OW_},
        {"b", (uint8_t)_B_},
        {"ch", (uint8_t)_CH_},
        {"d", (uint8_t)_D_},
        {"dh", (uint8_t)_DH_},
        {"f", (uint8_t)_F_},
        {"g", (uint8_t)_G_},
        {"hh", (uint8_t)_HH_},
        {"jh", (uint8_t)_JH_},
        {"k", (uint8_t)_K_},
        {"l", (uint8_t)_L_},
        {"m", (uint8_t)_M_},
        {"n", (uint8_t)_N_},
        {"ng", (uint8_t)_NG_},
        {"p", (uint8_t)_P_},
        {"r", (uint8_t)_R_},
        {"s", (uint8_t)_S_},
        {"sh", (uint8_t)_SH_},
        {"t", (uint8_t)_T_},
        {"th", (uint8_t)_TH_},
        {"v", (uint8_t)_V_},
        {"w", (uint8_t)_W_},
        {"y", (uint8_t)_Y_},
        {"z", (uint8_t)_Z_},
        {"zh", (uint8_t)_ZH_},
    };
    for(size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if(strlen(kMap[i].name) == len && memcmp(kMap[i].name, base, len) == 0) {
            *id = kMap[i].id;
            return true;
        }
    }
    return false;
}

// Maps one flite phone symbol (e.g. "aa1", "ax0", "b") to a PhonemeDefs id
// and a stress level. flite only ever emits '0' (unstressed) or '1' (primary)
static void LetterToSoundFlite_EmitPhone(const char* symbol, size_t len, uint8_t** outPhons, uint8_t** outStress) {
    uint8_t stress = 0, id = 0;
    if(len > 0 && (symbol[len - 1] == '0' || symbol[len - 1] == '1')) {
        stress = (symbol[len - 1] == '1') ? 1 : 0;
        len--;
    }
    if(len == 2 && memcmp(symbol, "ah", 2) == 0) {
        id = (stress == 1) ? (uint8_t)_AH_ : (uint8_t)_AX_;
    } else if(!LetterToSoundFlite_MapBasePhone(symbol, len, &id)) {
        return;
    }
    arrput(*outPhons, id);
    arrput(*outStress, stress);
}

void LetterToSoundFlite_Init(void) {
    if(LetterToSoundFlite_initDone) {
        return;
    }
    LetterToSoundFlite_initDone = true;
    // a build without the asset leaves the model empty and falls back to the NRL rules
    Asset asset = Asset_Find("flite.lts");
    if(asset.data == NULL || asset.size < LetterToSoundFlite_kHeaderBytes || memcmp(asset.data, "FLT1", 4) != 0) {
        return;
    }
    size_t	pos    = LetterToSoundFlite_kHeaderBytes;
    int32_t phones = 0;
    while(pos < asset.size && asset.data[pos] != 0) {
        const void* end = memchr(asset.data + pos, 0, asset.size - pos);
        if(end == NULL) {
            return;
        }
        if(phones < LetterToSoundFlite_kMaxPhones) {
            LetterToSoundFlite_phoneTable[phones++] = (const char*)asset.data + pos;
        }
        pos = (size_t)((const uint8_t*)end - asset.data) + 1;
    }
    if(pos >= asset.size) {
        return;
    }
    for(int32_t i = 0; i < LetterToSoundFlite_kLetterCount; i++) {
        LetterToSoundFlite_letterIndex[i] = (cst_lts_addr)(asset.data[4 + i * 2] | (asset.data[4 + i * 2 + 1] << 8));
    }
    // 4-letter context each side, one extra byte for the empty feature string
    LetterToSoundFlite_rules.name		     = (char*)"cmu";
    LetterToSoundFlite_rules.letter_index	     = LetterToSoundFlite_letterIndex;
    LetterToSoundFlite_rules.models		     = asset.data + pos + 1;
    LetterToSoundFlite_rules.phone_table	     = LetterToSoundFlite_phoneTable;
    LetterToSoundFlite_rules.context_window_size = 4;
    LetterToSoundFlite_rules.context_extra_feats = 1;
    LetterToSoundFlite_rules.letter_table	     = NULL;
    LetterToSoundFlite_stateCount		     = (asset.size - pos - 1) / 6;
}

bool LetterToSoundFlite_Convert(const char* word, size_t wordLen, uint8_t** phons, uint8_t** stress) {
    arrfree(*phons);
    arrfree(*stress);
    if(!LetterToSoundFlite_enabled || LetterToSoundFlite_stateCount == 0) {
        return false;
    }

    // lowercase and keep a-z only
    char*  w = (char*)malloc(wordLen + 1);
    size_t n = 0;
    for(size_t i = 0; i < wordLen; i++) {
        char c = word[i];
        if(c >= 'a' && c <= 'z') {
            w[n++] = c;
        } else if(c >= 'A' && c <= 'Z') {
            w[n++] = (char)(c - 'A' + 'a');
        }
    }
    w[n] = '\0';
    if(n > 0) {
        lts_apply(w, "", &LetterToSoundFlite_rules, phons, stress);
    }
    free(w);
    return *phons != NULL && arrlen(*phons) > 0;
}

void LetterToSoundFlite_SetEnabled(bool enabled) {
    LetterToSoundFlite_enabled = enabled;
}

bool LetterToSoundFlite_Enabled(void) {
    return LetterToSoundFlite_enabled;
}
