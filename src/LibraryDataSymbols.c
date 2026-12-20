#include "../include/LibraryData.h"
#include "../include/PhonemeDefs.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Per-symbol phoneme sequences; all const, live in flash via XIP.
static const uint8_t LibraryData_kSym_sp[]	 = {_S_, _P_, _EY_, _S_};								    // " "
static const uint8_t LibraryData_kSym_ex[]	 = {_EH_, _K_, _S_, _K_, _L_, _AX_, _M_, kOpStress1, _EY_, _SH_, _AX_, _N_}; // "!"
static const uint8_t LibraryData_kSym_qt[]	 = {_K_, _W_, kOpStress1, _OW_, _T_};							    // "\""
static const uint8_t LibraryData_kSym_hs[]	 = {_N_, kOpStress1, _AH_, _M_, _B_, _ER_};						    // "#"
static const uint8_t LibraryData_kSym_dl[]	 = {_D_, kOpStress1, _AA_, _L_, _ER_, _Z_};					    // "$"
static const uint8_t LibraryData_kSym_pc[]	 = {_P_, _ER_, _S_, kOpStress1, _EH_, _N_, _T_};				    // "%"
static const uint8_t LibraryData_kSym_am[]	 = {kOpStress2, _EH_, _N_, _D_};						    // "&"
static const uint8_t LibraryData_kSym_ap[]	 = {_AX_, _P_, kOpStress1, _AA_, _S_, _T_, _R_, _AX_, _F_, _IY_};		    // "'"
static const uint8_t LibraryData_kSym_op[]	 = {kOpStress1, _OW_, _P_, _AX_, _N_, 60, _P_, _AX_, _R_, kOpStress1, _EH_, _N_, _TH_, _AX_, _S_, _IH_, _S_}; // "("
static const uint8_t LibraryData_kSym_cp[]	 = {_K_, _L_, kOpStress1, _OW_, _Z_, 60, _P_, _AX_, _R_, kOpStress1, _EH_, _N_, _TH_, _AX_, _S_, _IH_, _S_};  // ")"
static const uint8_t LibraryData_kSym_as[]	 = {kOpStress1, _AE_, _S_, _T_, _AX_, _R_, _IH_, _S_, _K_};		    // "*"
static const uint8_t LibraryData_kSym_pl[]	 = {_P_, _L_, kOpStress1, _AH_, _S_};					    // "+"
static const uint8_t LibraryData_kSym_cm[]	 = {_K_, kOpStress1, _AA_, _M_, _AX_};					    // ","
static const uint8_t LibraryData_kSym_hy[]	 = {_HH_, kOpStress1, _AY_, _F_, _AX_, _N_};				    // "-"
static const uint8_t LibraryData_kSym_pd[]	 = {_P_, kOpStress1, _IH_, _R_, _IY_, _AX_, _D_};			    // "."
static const uint8_t LibraryData_kSym_sl[]	 = {_S_, _L_, kOpStress1, _AE_, _SH_};					    // "/"
static const uint8_t LibraryData_kSym_d0[]	 = {_Z_, kOpStress1, _IH_, _R_, kOpStress2, _OW_};			    // "0"
static const uint8_t LibraryData_kSym_d1[]	 = {_W_, kOpStress1, _AH_, _N_};						    // "1"
static const uint8_t LibraryData_kSym_10[]	 = {_T_, kOpStress1, _EH_, _N_};						    // "10"
static const uint8_t LibraryData_kSym_100[]	 = {_HH_, kOpStress1, _AH_, _N_, _D_, _R_, _IX_, _D_};			    // "100"
static const uint8_t LibraryData_kSym_1E1[]	 = {_TH_, kOpStress1, _AW_, _Z_, _IX_, _N_, _D_};			    // "1E1" thousand
static const uint8_t LibraryData_kSym_1E10[]	 = {_N_, _AA_, _N_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};		    // "1E10" nonillion
static const uint8_t LibraryData_kSym_1E11[]	 = {_D_, _EH_, _S_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};		    // "1E11" decillion
static const uint8_t LibraryData_kSym_1E2[]	 = {_M_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};			    // "1E2" million
static const uint8_t LibraryData_kSym_1E3[]	 = {_B_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};			    // "1E3" billion
static const uint8_t LibraryData_kSym_1E4[]	 = {_T_, _R_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};		    // "1E4" trillion
static const uint8_t LibraryData_kSym_1E5[]	 = {_K_, _W_, _AA_, _D_, _R_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};	    // "1E5" quadrillion
static const uint8_t LibraryData_kSym_1E6[]	 = {_K_, _W_, _IH_, _N_, _T_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};	    // "1E6" quintillion
static const uint8_t LibraryData_kSym_1E7[]	 = {_S_, _EH_, _K_, _S_, _T_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};	    // "1E7" sextillion
static const uint8_t LibraryData_kSym_1E8[]	 = {_S_, _EH_, _P_, _T_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};	    // "1E8" septillion
static const uint8_t LibraryData_kSym_1E9[]	 = {_AA_, _K_, _T_, kOpStress1, _IH_, _L_, _Y_, _IX_, _N_};		    // "1E9" octillion
static const uint8_t LibraryData_kSym_11[]	 = {_IH_, _L_, kOpStress1, _EH_, _V_, _AX_, _N_};			    // "11"
static const uint8_t LibraryData_kSym_12[]	 = {_T_, _W_, kOpStress1, _EH_, _L_, _V_};				    // "12"
static const uint8_t LibraryData_kSym_13[]	 = {_TH_, kOpStress2, _ER_, _T_, kOpStress1, _IY_, _N_};		    // "13"
static const uint8_t LibraryData_kSym_14[]	 = {_F_, kOpStress2, _AO_, _R_, _T_, kOpStress1, _IY_, _N_};		    // "14"
static const uint8_t LibraryData_kSym_15[]	 = {_F_, kOpStress2, _IH_, _F_, _T_, kOpStress1, _IY_, _N_};		    // "15"
static const uint8_t LibraryData_kSym_16[]	 = {_S_, kOpStress2, _IH_, _K_, _S_, _T_, kOpStress1, _IY_, _N_};	    // "16"
static const uint8_t LibraryData_kSym_17[]	 = {_S_, kOpStress2, _EH_, _V_, _IX_, _N_, _T_, kOpStress1, _IY_, _N_};	    // "17"
static const uint8_t LibraryData_kSym_18[]	 = {kOpStress2, _EY_, _T_, kOpStress1, _IY_, _N_};		    // "18"
static const uint8_t LibraryData_kSym_19[]	 = {_N_, kOpStress2, _AY_, _N_, _T_, kOpStress1, _IY_, _N_};		    // "19"
static const uint8_t LibraryData_kSym_d2[]	 = {_T_, kOpStress1, _UW_};						    // "2"
static const uint8_t LibraryData_kSym_20[]	 = {_T_, _W_, kOpStress1, _EH_, _N_, _T_, _IY_};			    // "20"
static const uint8_t LibraryData_kSym_d3[]	 = {_TH_, _R_, kOpStress1, _IY_};					    // "3"
static const uint8_t LibraryData_kSym_30[]	 = {_TH_, kOpStress1, _ER_, _D_, _IY_};				    // "30"
static const uint8_t LibraryData_kSym_d4[]	 = {_F_, kOpStress1, _AO_, _R_};					    // "4"
static const uint8_t LibraryData_kSym_40[]	 = {_F_, kOpStress1, _AO_, _R_, _D_, _IY_};				    // "40"
static const uint8_t LibraryData_kSym_d5[]	 = {_F_, kOpStress1, _AY_, _V_};					    // "5"
static const uint8_t LibraryData_kSym_50[]	 = {_F_, kOpStress1, _IH_, _F_, _T_, _IY_};				    // "50"
static const uint8_t LibraryData_kSym_d6[]	 = {_S_, kOpStress1, _IH_, _K_, _S_};					    // "6"
static const uint8_t LibraryData_kSym_60[]	 = {_S_, kOpStress1, _IH_, _K_, _S_, _T_, _IY_};			    // "60"
static const uint8_t LibraryData_kSym_d7[]	 = {_S_, kOpStress1, _EH_, _V_, _AX_, _N_};				    // "7"
static const uint8_t LibraryData_kSym_70[]	 = {_S_, kOpStress1, _EH_, _V_, _IX_, _N_, _T_, _IY_};		    // "70"
static const uint8_t LibraryData_kSym_d8[]	 = {kOpStress1, _EY_, _T_};						    // "8"
static const uint8_t LibraryData_kSym_80[]	 = {kOpStress1, _EY_, _D_, _IY_};					    // "80"
static const uint8_t LibraryData_kSym_d9[]	 = {_N_, kOpStress1, _AY_, _N_};					    // "9"
static const uint8_t LibraryData_kSym_90[]	 = {_N_, kOpStress1, _AY_, _N_, _T_, _IY_};				    // "90"
static const uint8_t LibraryData_kSym_cn[]	 = {_K_, kOpStress1, _OW_, _L_, _AX_, _N_};				    // ":"
static const uint8_t LibraryData_kSym_sc[]	 = {_S_, kOpStress1, _EH_, _M_, _IY_, 60, _K_, _OW_, _L_, _AX_, _N_};	    // ";"
static const uint8_t LibraryData_kSym_lt[]	 = {_L_, kOpStress1, _EH_, _S_, 60, _DH_, kOpStress1, _AE_, _N_};	    // "<"
static const uint8_t LibraryData_kSym_eq[]	 = {kOpStress1, _IY_, _K_, _W_, _AX_, _L_, _Z_};		    // "="
static const uint8_t LibraryData_kSym_gt[]	 = {_G_, _R_, kOpStress1, _EY_, _T_, _ER_, 60, _DH_, kOpStress2, _AE_, _N_}; // ">"
static const uint8_t LibraryData_kSym_qm[]	 = {_K_, _W_, kOpStress1, _EH_, _S_, _CH_, _AX_, _N_};		    // "?"
static const uint8_t LibraryData_kSym_at[]	 = {kOpStress1, _AE_, _T_};						    // "@"
static const uint8_t LibraryData_kSym_LA[]	 = {kOpStress1, _EY_};							    // "A"
static const uint8_t LibraryData_kSym_LB[]	 = {_B_, kOpStress1, _IY_};						    // "B"
static const uint8_t LibraryData_kSym_LC[]	 = {_S_, kOpStress1, _IY_};						    // "C"
static const uint8_t LibraryData_kSym_LD[]	 = {_D_, kOpStress1, _IY_};						    // "D"
static const uint8_t LibraryData_kSym_LE[]	 = {kOpStress1, _IY_};							    // "E"
static const uint8_t LibraryData_kSym_LF[]	 = {kOpStress1, _EH_, _F_};						    // "F"
static const uint8_t LibraryData_kSym_LG[]	 = {_JH_, kOpStress1, _IY_};						    // "G"
static const uint8_t LibraryData_kSym_LH[]	 = {kOpStress1, _EY_, _CH_};						    // "H"
static const uint8_t LibraryData_kSym_LI[]	 = {_AY_};								    // "I"
static const uint8_t LibraryData_kSym_LJ[]	 = {_JH_, kOpStress1, _EY_};						    // "J"
static const uint8_t LibraryData_kSym_LK[]	 = {_K_, kOpStress1, _EY_};						    // "K"
static const uint8_t LibraryData_kSym_LL[]	 = {kOpStress1, _EH_, _L_};						    // "L"
static const uint8_t LibraryData_kSym_LM[]	 = {kOpStress1, _EH_, _M_};						    // "M"
static const uint8_t LibraryData_kSym_LN[]	 = {kOpStress1, _EH_, _N_};						    // "N"
static const uint8_t LibraryData_kSym_LO[]	 = {kOpStress1, _OW_};							    // "O"
static const uint8_t LibraryData_kSym_LP[]	 = {_P_, kOpStress1, _IY_};						    // "P"
static const uint8_t LibraryData_kSym_LQ[]	 = {_K_, _Y_, kOpStress1, _UW_};					    // "Q"
static const uint8_t LibraryData_kSym_LR[]	 = {kOpStress1, _AR_};							    // "R"
static const uint8_t LibraryData_kSym_LS[]	 = {kOpStress1, _EH_, _S_};						    // "S"
static const uint8_t LibraryData_kSym_LT[]	 = {_T_, kOpStress1, _IY_};						    // "T"
static const uint8_t LibraryData_kSym_LU[]	 = {_Y_, kOpStress1, _UW_};						    // "U"
static const uint8_t LibraryData_kSym_LV[]	 = {_V_, kOpStress1, _IY_};						    // "V"
static const uint8_t LibraryData_kSym_LW[]	 = {_D_, kOpStress1, _AH_, _B_, _AX_, _L_, 60, _Y_, kOpStress2, _UW_}; // "W"
static const uint8_t LibraryData_kSym_LX[]	 = {kOpStress1, _EH_, _K_, _S_};					    // "X"
static const uint8_t LibraryData_kSym_LY[]	 = {_W_, kOpStress1, _AY_};						    // "Y"
static const uint8_t LibraryData_kSym_LZ[]	 = {_Z_, kOpStress1, _IY_};						    // "Z"
static const uint8_t LibraryData_kSym_ob[]	 = {kOpStress1, _OW_, _P_, _AX_, _N_, 60, _B_, _R_, kOpStress1, _AE_, _K_, _IH_, _T_}; // "["

typedef struct {
	const char*    key;
	const uint8_t* data;
	uint8_t        len;
} LibraryData_SymEntry;

// Table is ordered by strcmp (ASCII lexicographic) for future binary-search upgrade.
static const LibraryData_SymEntry LibraryData_kSymbols[] = {
    {" ", LibraryData_kSym_sp, sizeof(LibraryData_kSym_sp)},
    {"!", LibraryData_kSym_ex, sizeof(LibraryData_kSym_ex)},
    {"\"", LibraryData_kSym_qt, sizeof(LibraryData_kSym_qt)},
    {"#", LibraryData_kSym_hs, sizeof(LibraryData_kSym_hs)},
    {"$", LibraryData_kSym_dl, sizeof(LibraryData_kSym_dl)},
    {"%", LibraryData_kSym_pc, sizeof(LibraryData_kSym_pc)},
    {"&", LibraryData_kSym_am, sizeof(LibraryData_kSym_am)},
    {"'", LibraryData_kSym_ap, sizeof(LibraryData_kSym_ap)},
    {"(", LibraryData_kSym_op, sizeof(LibraryData_kSym_op)},
    {")", LibraryData_kSym_cp, sizeof(LibraryData_kSym_cp)},
    {"*", LibraryData_kSym_as, sizeof(LibraryData_kSym_as)},
    {"+", LibraryData_kSym_pl, sizeof(LibraryData_kSym_pl)},
    {",", LibraryData_kSym_cm, sizeof(LibraryData_kSym_cm)},
    {"-", LibraryData_kSym_hy, sizeof(LibraryData_kSym_hy)},
    {".", LibraryData_kSym_pd, sizeof(LibraryData_kSym_pd)},
    {"/", LibraryData_kSym_sl, sizeof(LibraryData_kSym_sl)},
    {"0", LibraryData_kSym_d0, sizeof(LibraryData_kSym_d0)},
    {"1", LibraryData_kSym_d1, sizeof(LibraryData_kSym_d1)},
    {"10", LibraryData_kSym_10, sizeof(LibraryData_kSym_10)},
    {"100", LibraryData_kSym_100, sizeof(LibraryData_kSym_100)},
    {"1E1", LibraryData_kSym_1E1, sizeof(LibraryData_kSym_1E1)},
    {"1E10", LibraryData_kSym_1E10, sizeof(LibraryData_kSym_1E10)},
    {"1E11", LibraryData_kSym_1E11, sizeof(LibraryData_kSym_1E11)},
    {"1E2", LibraryData_kSym_1E2, sizeof(LibraryData_kSym_1E2)},
    {"1E3", LibraryData_kSym_1E3, sizeof(LibraryData_kSym_1E3)},
    {"1E4", LibraryData_kSym_1E4, sizeof(LibraryData_kSym_1E4)},
    {"1E5", LibraryData_kSym_1E5, sizeof(LibraryData_kSym_1E5)},
    {"1E6", LibraryData_kSym_1E6, sizeof(LibraryData_kSym_1E6)},
    {"1E7", LibraryData_kSym_1E7, sizeof(LibraryData_kSym_1E7)},
    {"1E8", LibraryData_kSym_1E8, sizeof(LibraryData_kSym_1E8)},
    {"1E9", LibraryData_kSym_1E9, sizeof(LibraryData_kSym_1E9)},
    {"11", LibraryData_kSym_11, sizeof(LibraryData_kSym_11)},
    {"12", LibraryData_kSym_12, sizeof(LibraryData_kSym_12)},
    {"13", LibraryData_kSym_13, sizeof(LibraryData_kSym_13)},
    {"14", LibraryData_kSym_14, sizeof(LibraryData_kSym_14)},
    {"15", LibraryData_kSym_15, sizeof(LibraryData_kSym_15)},
    {"16", LibraryData_kSym_16, sizeof(LibraryData_kSym_16)},
    {"17", LibraryData_kSym_17, sizeof(LibraryData_kSym_17)},
    {"18", LibraryData_kSym_18, sizeof(LibraryData_kSym_18)},
    {"19", LibraryData_kSym_19, sizeof(LibraryData_kSym_19)},
    {"2", LibraryData_kSym_d2, sizeof(LibraryData_kSym_d2)},
    {"20", LibraryData_kSym_20, sizeof(LibraryData_kSym_20)},
    {"3", LibraryData_kSym_d3, sizeof(LibraryData_kSym_d3)},
    {"30", LibraryData_kSym_30, sizeof(LibraryData_kSym_30)},
    {"4", LibraryData_kSym_d4, sizeof(LibraryData_kSym_d4)},
    {"40", LibraryData_kSym_40, sizeof(LibraryData_kSym_40)},
    {"5", LibraryData_kSym_d5, sizeof(LibraryData_kSym_d5)},
    {"50", LibraryData_kSym_50, sizeof(LibraryData_kSym_50)},
    {"6", LibraryData_kSym_d6, sizeof(LibraryData_kSym_d6)},
    {"60", LibraryData_kSym_60, sizeof(LibraryData_kSym_60)},
    {"7", LibraryData_kSym_d7, sizeof(LibraryData_kSym_d7)},
    {"70", LibraryData_kSym_70, sizeof(LibraryData_kSym_70)},
    {"8", LibraryData_kSym_d8, sizeof(LibraryData_kSym_d8)},
    {"80", LibraryData_kSym_80, sizeof(LibraryData_kSym_80)},
    {"9", LibraryData_kSym_d9, sizeof(LibraryData_kSym_d9)},
    {"90", LibraryData_kSym_90, sizeof(LibraryData_kSym_90)},
    {":", LibraryData_kSym_cn, sizeof(LibraryData_kSym_cn)},
    {";", LibraryData_kSym_sc, sizeof(LibraryData_kSym_sc)},
    {"<", LibraryData_kSym_lt, sizeof(LibraryData_kSym_lt)},
    {"=", LibraryData_kSym_eq, sizeof(LibraryData_kSym_eq)},
    {">", LibraryData_kSym_gt, sizeof(LibraryData_kSym_gt)},
    {"?", LibraryData_kSym_qm, sizeof(LibraryData_kSym_qm)},
    {"@", LibraryData_kSym_at, sizeof(LibraryData_kSym_at)},
    {"A", LibraryData_kSym_LA, sizeof(LibraryData_kSym_LA)},
    {"B", LibraryData_kSym_LB, sizeof(LibraryData_kSym_LB)},
    {"C", LibraryData_kSym_LC, sizeof(LibraryData_kSym_LC)},
    {"D", LibraryData_kSym_LD, sizeof(LibraryData_kSym_LD)},
    {"E", LibraryData_kSym_LE, sizeof(LibraryData_kSym_LE)},
    {"F", LibraryData_kSym_LF, sizeof(LibraryData_kSym_LF)},
    {"G", LibraryData_kSym_LG, sizeof(LibraryData_kSym_LG)},
    {"H", LibraryData_kSym_LH, sizeof(LibraryData_kSym_LH)},
    {"I", LibraryData_kSym_LI, sizeof(LibraryData_kSym_LI)},
    {"J", LibraryData_kSym_LJ, sizeof(LibraryData_kSym_LJ)},
    {"K", LibraryData_kSym_LK, sizeof(LibraryData_kSym_LK)},
    {"L", LibraryData_kSym_LL, sizeof(LibraryData_kSym_LL)},
    {"M", LibraryData_kSym_LM, sizeof(LibraryData_kSym_LM)},
    {"N", LibraryData_kSym_LN, sizeof(LibraryData_kSym_LN)},
    {"O", LibraryData_kSym_LO, sizeof(LibraryData_kSym_LO)},
    {"P", LibraryData_kSym_LP, sizeof(LibraryData_kSym_LP)},
    {"Q", LibraryData_kSym_LQ, sizeof(LibraryData_kSym_LQ)},
    {"R", LibraryData_kSym_LR, sizeof(LibraryData_kSym_LR)},
    {"S", LibraryData_kSym_LS, sizeof(LibraryData_kSym_LS)},
    {"T", LibraryData_kSym_LT, sizeof(LibraryData_kSym_LT)},
    {"U", LibraryData_kSym_LU, sizeof(LibraryData_kSym_LU)},
    {"V", LibraryData_kSym_LV, sizeof(LibraryData_kSym_LV)},
    {"W", LibraryData_kSym_LW, sizeof(LibraryData_kSym_LW)},
    {"X", LibraryData_kSym_LX, sizeof(LibraryData_kSym_LX)},
    {"Y", LibraryData_kSym_LY, sizeof(LibraryData_kSym_LY)},
    {"Z", LibraryData_kSym_LZ, sizeof(LibraryData_kSym_LZ)},
    {"[", LibraryData_kSym_ob, sizeof(LibraryData_kSym_ob)},
};

static const size_t LibraryData_kSymbolCount =
    sizeof(LibraryData_kSymbols) / sizeof(LibraryData_kSymbols[0]);

const uint8_t* LibraryData_FindSymbol(const char* key, size_t* sz) {
	if(key != NULL) {
		for(size_t i = 0; i < LibraryData_kSymbolCount; i++) {
			if(strcmp(key, LibraryData_kSymbols[i].key) == 0) {
				if(sz != NULL) {
					*sz = LibraryData_kSymbols[i].len;
				}
				return LibraryData_kSymbols[i].data;
			}
		}
	}
	if(sz != NULL) {
		*sz = 0;
	}
	return NULL;
}
