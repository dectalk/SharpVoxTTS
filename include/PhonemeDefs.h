#ifndef SHARPVOX_PHONEME_DEFS_H
#define SHARPVOX_PHONEME_DEFS_H

// Phoneme IDs and stream opcodes shared with C code.
// Add values here only when a C port needs them.

enum {
	_IY_ = 0,
	_IH_ = 1,
	_EH_ = 2,
	_AE_ = 3,
	_IX_ = 4,
	_AX_ = 5,
	_ER_ = 6,
	_AH_ = 7,
	_AA_ = 8,
	_AO_ = 9,
	_UW_ = 11,
	_EY_ = 12,
	_AY_ = 13,
	_AW_ = 15,
	_OW_ = 16,
	_M_  = 24,
	_N_  = 25,
	_W_  = 27,
	_Y_  = 28,
	_R_  = 29,
	_L_  = 30,
	_F_  = 35,
	_V_  = 36,
	_S_  = 39,
	_Z_  = 40,
	_SH_ = 41,
	_P_  = 44,
	_B_  = 45,
	_T_  = 46,
	_D_  = 47,
	_K_  = 48,
	_G_  = 49,
	_JH_ = 51
};

enum {
	kOpStress1 = 56,
	kOpStress2 = 57,
	kOpWord    = 64
};

#endif // SHARPVOX_PHONEME_DEFS_H
