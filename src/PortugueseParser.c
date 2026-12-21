#include "../include/PortugueseParser.h"
#include "../include/Helpers.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"

#include <string.h>
static const char32_t* const PortugueseParser_kVow   = U"aeiouáéíóúâêôãõàü";
static const char32_t* const PortugueseParser_kAcute = U"áéíóúâêô"; // acute and circumflex win over tilde
static const char32_t* const PortugueseParser_kTilde = U"ãõ";
static const char32_t* const PortugueseParser_kFront = U"eiéíê";

// articles, prepositions, clitic pronouns, conjunctions
static const char32_t* const PortugueseParser_kClitics =
    U" o a os as de do da dos das em no na nos nas e que se me te lhe lhes por pelo pela pelos pelas "
    U"pra pro para com sem mas ou nem um uma ao aos à às num numa dum duma ";

// stressed e/o quality the ending rules get wrong, kept short so there is no dictionary
static const char32_t* const PortugueseParser_kOpen =
    U" ela elas dela delas nela nelas aquela aquelas daquela naquela esta essa deve devem leve breve dez "
    U"peça começa começam ideia ideias assembleia europeia plateia geleia coreia eram era disseram fizeram "
    U"tiveram estiveram puderam quiseram souberam vieram trouxeram houveram tiver estiver puder quiser "
    U"souber fizer disser trouxer couber houver tivesse estivesse pudesse quisesse soubesse fizesse "
    U"dissesse trouxesse houvesse tivessem estivessem pudessem quisessem soubessem fizessem dissessem "
    U"pedra quer qualquer mulher colher sete pé fé época perto certo certa festa resto porta portas morte "
    U"forte corte forma nossa nosso nossos nossas sol olhos novos povos jogos corpos fogos ovos porcos "
    U"mortos postos deram der sequer peço olha redor major ";
static const char32_t* const PortugueseParser_kClosed =
    U" ele eles dele deles nele neles aquele aqueles daquele naquele este estes deste destes neste nestes "
    U"esse esses desse desses nesse nesses mesmo mesma mesmos mesmas cabelo cabelos planeta emprego "
    U"prometo governo conselho chega medo segredo dedo cedo selo garoto garota garotos garotas jogo fogo "
    U"corpo boca força acordo esposa povo novo todo toda todos todas sobre sob conosco escolha olho bolso "
    U"gosto rosto ovo porco morto posto foram fosse fossem fome nome homem homens cerca verde esquerda "
    U"perda termos termo estrela estrelas gelo dedos preto parede doce moça bolo bolsa forças porra desde "
    U"vezes erro hoje porque serem ";

// x between vowels that is [ks], [s] or [z] instead of the default [S]
static const char32_t* const PortugueseParser_kXKs =
    U" táxi taxi sexo fixo fixa fixar tóxico tóxica nexo anexo reflexo complexo complexa axila oxigênio "
    U"boxe látex léxico máximo maxila paradoxo ortodoxo ortodoxa flexível sexual sexy tórax intoxicar "
    U"duplex xérox fax ";
static const char32_t* const PortugueseParser_kXS =
    U" próximo próxima próximos próximas máximo máxima auxílio auxiliar trouxe trouxer trouxeram sintaxe "
    U"expor ";
static const char32_t* const PortugueseParser_kXZ = U" exame exemplo existir exato exata exército êxito ";

static bool PortugueseParser_In(char32_t c, const char32_t* set) {
	if(c == 0) {
		return false;
	}
	for(; *set != 0; set++) {
		if(*set == c) {
			return true;
		}
	}
	return false;
}

// list holds space separated words with a space at each end
static bool PortugueseParser_InList(const char32_t* w, int32_t n, const char32_t* list) {
	for(const char32_t* p = list; *p != 0; p++) {
		if(*p != U' ') {
			continue;
		}
		int32_t k = 0;
		while(k < n && p[1 + k] == w[k]) {
			k++;
		}
		if(k == n && p[1 + n] == U' ') {
			return true;
		}
	}
	return false;
}

static int32_t PortugueseParser_Len(const char32_t* s) {
	int32_t n = 0;
	while(s[n] != 0) {
		n++;
	}
	return n;
}

// w[0, n) equals the whole of lit
static bool PortugueseParser_Eq(const char32_t* w, int32_t n, const char32_t* lit) {
	return n == PortugueseParser_Len(lit) && memcmp(w, lit, (size_t)n * sizeof(char32_t)) == 0;
}

static bool PortugueseParser_EndsWith(const char32_t* w, int32_t n, const char32_t* end) {
	int32_t e = PortugueseParser_Len(end);
	return n >= e && memcmp(w + n - e, end, (size_t)e * sizeof(char32_t)) == 0;
}

static char32_t PortugueseParser_Base(char32_t c) {
	switch(c) {
		case U'á':
		case U'â':
		case U'ã':
		case U'à':
			return U'a';
		case U'é':
		case U'ê':
			return U'e';
		case U'í':
			return U'i';
		case U'ó':
		case U'ô':
		case U'õ':
			return U'o';
		case U'ú':
		case U'ü':
			return U'u';
		default:
			return c;
	}
}

typedef struct PortugueseParser_Word {
	const char32_t* w;
	int32_t		n;
} PortugueseParser_Word;

static char32_t PortugueseParser_At(const PortugueseParser_Word* W, int32_t i) {
	return (i >= 0 && i < W->n) ? W->w[(size_t)i] : 0;
}
static bool PortugueseParser_V(const PortugueseParser_Word* W, int32_t i) {
	return PortugueseParser_In(PortugueseParser_At(W, i), PortugueseParser_kVow);
}
// letter after i is last one, or last before a final s
static bool PortugueseParser_AtEnd(const PortugueseParser_Word* W, int32_t i) {
	return i == W->n - 1 || (i == W->n - 2 && W->w[(size_t)W->n - 1] == U's');
}

// falling diphthong i/u and u in qu/gu are glides
// stb_ds array, caller frees
static bool* PortugueseParser_Glides(const PortugueseParser_Word* W) {
	bool* glide = NULL;
	for(int32_t i = 0; i < W->n; i++) {
		arrput(glide, false);
	}
	for(int32_t i = 0; i < W->n; i++) {
		char32_t c = PortugueseParser_At(W, i);
		if(!PortugueseParser_In(c, PortugueseParser_kVow)) {
			continue;
		}
		if(PortugueseParser_In(c, U"uü") && i > 0 && PortugueseParser_In(PortugueseParser_At(W, i - 1), U"qg") && PortugueseParser_V(W, i + 1)) {
			glide[(size_t)i] = true;
			continue;
		}
		if(!PortugueseParser_In(c, U"iu") || i == 0 || !PortugueseParser_V(W, i - 1) || glide[(size_t)i - 1]) {
			continue;
		}
		char32_t prev = PortugueseParser_At(W, i - 1), nxt = PortugueseParser_At(W, i + 1), nxt2 = PortugueseParser_At(W, i + 2);
		// rainha, cair, raiz, ruim, ainda, juiz
		if(nxt == U'n' && nxt2 == U'h') {
			continue;
		}
		if(PortugueseParser_In(nxt, U"mnrlz") && (nxt2 == 0 || (!PortugueseParser_In(nxt2, PortugueseParser_kVow) && nxt2 != U'h' && nxt2 != nxt))) {
			if(!(c == U'u' && nxt == U'i')) {
				continue;
			}
		}
		// same vowel twice is two syllables (xiita)
		if(PortugueseParser_Base(prev) == c) {
			continue;
		}
		// the final u glides
		if(c == U'i' && nxt == U'u' && i + 2 == W->n) {
			continue;
		}
		glide[(size_t)i] = true;
	}
	return glide;
}

static int32_t PortugueseParser_StressIndex(const PortugueseParser_Word* W, const int32_t* nuc, int32_t nucN) {
	if(nucN == 0) {
		return -1;
	}
	const char32_t* const marksList[] = {PortugueseParser_kAcute, PortugueseParser_kTilde};
	for(int32_t m = 0; m < 2; m++) {
		for(int32_t k = 0; k < nucN; k++) {
			if(PortugueseParser_In(PortugueseParser_At(W, nuc[k]), marksList[m])) {
				return nuc[k];
			}
		}
	}
	if(nucN == 1) {
		return nuc[0];
	}
	char32_t end = PortugueseParser_At(W, W->n - 1);
	if(PortugueseParser_In(end, U"rlzx") || end == U'n') {
		return nuc[nucN - 1];
	}
	const char32_t* const endings[] = {U"im", U"om", U"um", U"ins", U"ons", U"uns"};
	for(int32_t e = 0; e < 6; e++) {
		if(PortugueseParser_EndsWith(W->w, W->n, endings[e])) {
			return nuc[nucN - 1];
		}
	}
	if(PortugueseParser_In(end, U"iu") || (end == U's' && W->n > 1 && PortugueseParser_In(PortugueseParser_At(W, W->n - 2), U"iu"))) {
		return nuc[nucN - 1];
	}
	return nuc[nucN - 2];
}

// vowel at i closed by m/n that is not before a vowel or h
static bool PortugueseParser_NasalCoda(const PortugueseParser_Word* W, int32_t i) {
	int32_t j = i + 1;
	if(!PortugueseParser_In(PortugueseParser_At(W, j), U"mn")) {
		return false;
	}
	return j + 1 >= W->n || (!PortugueseParser_V(W, j + 1) && PortugueseParser_At(W, j + 1) != U'h');
}

typedef struct PortugueseParser_Ending {
	const char32_t* rest;
	bool		open;
} PortugueseParser_Ending;

// stressed e/o quality from the word ending (Vecchietti tables 3.4-3.9), true = open
static bool PortugueseParser_OpenMid(const PortugueseParser_Word* W, int32_t i, bool stressed) {
	const char32_t* w     = W->w;
	int32_t		n     = W->n;
	char32_t	c     = PortugueseParser_At(W, i);
	const char32_t* rest  = w + i + 1;
	int32_t		restN = n - i - 1;
	if(!stressed) {
		return false;
	}
	if(PortugueseParser_InList(w, n, PortugueseParser_kOpen)) {
		return true;
	}
	if(PortugueseParser_InList(w, n, PortugueseParser_kClosed)) {
		return false;
	}
	bool lCoda = restN > 0 && rest[0] == U'l' && (restN == 1 || !PortugueseParser_In(rest[1], PortugueseParser_kVow)) &&
		     (restN < 2 || rest[1] != U'h');
	if(c == U'e') {
		if(lCoda) {
			return true; // papel, selva
		}
		static const PortugueseParser_Ending kE[] = {
		    {U"rra", 1}, {U"ne", 0}, {U"me", 0}, {U"la", 1}, {U"lo", 1}, {U"ssa", 1}, {U"sso", 1}, {U"sse", 0}, {U"sa", 0}, {U"so", 0}, {U"za", 0}, {U"sos", 0}, {U"r", 0}, {U"sta", 1}, {U"ste", 1}, {U"sto", 1}, {U"ce", 1}, {U"sce", 1}, {U"ja", 0}, {U"jo", 0}, {U"jas", 0}, {U"jos", 0}, {U"jam", 0}, {U"da", 0}, {U"do", 0}, {U"sma", 0}, {U"smo", 0}, {U"smas", 0}, {U"smos", 0}, {U"lha", 0}, {U"lho", 0}, {U"lhas", 0}, {U"lhos", 0}, {U"vo", 0}, {U"ça", 0}, {U"ço", 0}, {U"ços", 0}, {U"gra", 0}, {U"gro", 0}, {U"sas", 0}, {U"ses", 0}, {U"xta", 0}, {U"xto", 0}, {U"de", 1}, {U"to", 1}, {U"tos", 1}, {U"ram", 0}, {U"ta", 1}, {U"tas", 1}, {U"te", 1}, {U"z", 0}, {U"u", 0}, {U"us", 0}, {U"i", 0}, {U"ve", 0}};
		for(size_t k = 0; k < sizeof(kE) / sizeof(kE[0]); k++) {
			const PortugueseParser_Ending* e = &kE[k];
			if(PortugueseParser_Eq(rest, restN, e->rest)) {
				if((PortugueseParser_Eq(w, i, U"p") || PortugueseParser_Eq(w, i, U"mod")) &&
				   (PortugueseParser_Eq(rest, restN, U"la") || PortugueseParser_Eq(rest, restN, U"lo"))) {
					return false; // pela, pelo, modelo
				}
				if(PortugueseParser_Eq(w, n, U"velho") || PortugueseParser_Eq(w, n, U"velha") || PortugueseParser_Eq(w, n, U"velhos") ||
				   PortugueseParser_Eq(w, n, U"velhas")) {
					return true;
				}
				return e->open;
			}
		}
		if(restN >= 2 && rest[0] == U'r' && !PortugueseParser_In(rest[1], PortugueseParser_kVow)) {
			return true; // aberto, conversa
		}
		return !(restN >= 1 && rest[0] == U'i');
	}
	if(c == U'o') {
		if(lCoda) {
			return !PortugueseParser_Eq(w, n, U"gol"); // sol, futebol
		}
		if(restN > 0 && (rest[0] == U'u' || rest[0] == U'i')) {
			return false; // ou, oito
		}
		if(PortugueseParser_InList(w, n, U" maior maiores menor menores pior piores suor melhor melhores ")) {
			return true;
		}
		static const PortugueseParser_Ending kO[] = {
		    {U"a", 0}, {U"as", 0}, {U"so", 0}, {U"sa", 1}, {U"sas", 1}, {U"sos", 1}, {U"r", 0}, {U"z", 1}, {U"rre", 1}, {U"res", 0}, {U"bre", 1}, {U"bra", 1}, {U"ssa", 1}, {U"sse", 1}, {U"sso", 1}, {U"la", 1}, {U"te", 1}, {U"rno", 0}, {U"rro", 0}, {U"ço", 0}, {U"lha", 0}, {U"lho", 0}, {U"sto", 0}};
		for(size_t k = 0; k < sizeof(kO) / sizeof(kO[0]); k++) {
			if(PortugueseParser_Eq(rest, restN, kO[k].rest)) {
				return PortugueseParser_Eq(w, n, U"arroz") ? false : kO[k].open;
			}
		}
		if((PortugueseParser_Eq(rest, restN, U"ra") || PortugueseParser_Eq(rest, restN, U"ras")) && i > 0 &&
		   (PortugueseParser_In(PortugueseParser_At(W, i - 1), U"dr") || (i >= 2 && PortugueseParser_At(W, i - 2) == U's' && PortugueseParser_At(W, i - 1) == U's'))) {
			return false; // professora, pintora
		}
		return true; // sorte, reforma, and the default
	}
	return false;
}

static void PortugueseParser_Put(PortugueseParser_Phone** out, const char* prefix, const char* ph) {
	PortugueseParser_Phone p;
	memset(&p, 0, sizeof(p));
	size_t k = 0;
	for(; *prefix != 0; prefix++) {
		p.s[k++] = *prefix;
	}
	for(; *ph != 0 && k < sizeof(p.s) - 1; ph++) {
		p.s[k++] = *ph;
	}
	arrput(*out, p);
}

typedef struct PortugueseParser_Ctx {
	const PortugueseParser_Word* W;
	PortugueseParser_Phone**     out;
	int32_t			     n, st, lastNuc;
	bool			     wordEnd;
} PortugueseParser_Ctx;

// vowel phone, marked when it carries the stress
static void PortugueseParser_VPut(const PortugueseParser_Ctx* C, const char* ph, int32_t i) {
	PortugueseParser_Put(C->out, i == C->st ? "'" : "", ph);
}

// the letter at j sounds like [i]: i, or a final unstressed e
static bool PortugueseParser_NextIsI(const PortugueseParser_Ctx* C, int32_t j) {
	const PortugueseParser_Word* W = C->W;
	int32_t			     n = C->n, st = C->st;
	char32_t		     c = PortugueseParser_At(W, j);
	if(c == 0) {
		return false;
	}
	if(PortugueseParser_In(c, U"ií")) {
		return true;
	}
	if(c == U'e' && C->wordEnd && j != st && PortugueseParser_AtEnd(W, j)) {
		return j == C->lastNuc;
	}
	return c == U'e' && st >= 0 && j > st && PortugueseParser_V(W, j + 1) && (j + 2 == n || (j + 3 == n && PortugueseParser_At(W, n - 1) == U's'));
}

// stop before another consonant gets epenthetic i, advogado, ritmo, apto
static void PortugueseParser_Epenthesis(PortugueseParser_Phone** out, char32_t nx, const char32_t* keep) {
	if(nx != 0 && !PortugueseParser_In(nx, PortugueseParser_kVow) && !PortugueseParser_In(nx, keep)) {
		PortugueseParser_Put(out, "", "i");
	}
}

// stb_ds array, caller frees
static PortugueseParser_Phone* PortugueseParser_Phones(const char32_t* w, int32_t n, bool wordEnd) {
	PortugueseParser_Word	     Wd	   = {w, n};
	const PortugueseParser_Word* W	   = &Wd;
	bool*			     glide = PortugueseParser_Glides(W);
	int32_t*		     nuc   = NULL;
	for(int32_t i = 0; i < n; i++) {
		if(PortugueseParser_In(PortugueseParser_At(W, i), PortugueseParser_kVow) && !glide[(size_t)i]) {
			arrput(nuc, i);
		}
	}
	int32_t nucN	= (int32_t)arrlen(nuc);
	int32_t st	= PortugueseParser_InList(w, n, PortugueseParser_kClitics) ? -1 : PortugueseParser_StressIndex(W, nuc, nucN);
	int32_t lastNuc = nucN == 0 ? -1 : nuc[nucN - 1];
	arrfree(nuc);

	PortugueseParser_Phone* out = NULL;
	PortugueseParser_Ctx	C   = {W, &out, n, st, lastNuc, wordEnd};

	for(int32_t i = 0; i < n;) {
		char32_t c = PortugueseParser_At(W, i), nx = PortugueseParser_At(W, i + 1), prv = PortugueseParser_At(W, i - 1);
		bool	 stressed = i == st;
		if(PortugueseParser_In(c, PortugueseParser_kVow)) {
			char32_t b = PortugueseParser_Base(c);
			if(glide[(size_t)i]) {
				if(PortugueseParser_In(c, U"uü") && PortugueseParser_In(prv, U"qg")) {
					if(!(PortugueseParser_In(nx, PortugueseParser_kFront) && c != U'ü')) {
						PortugueseParser_Put(&out, "", "w");
					}
				} else if(PortugueseParser_In(prv, PortugueseParser_kTilde) ||
					  (arrlen(out) > 0 && arrlast(out).s[strlen(arrlast(out).s) - 1] == '~')) {
					PortugueseParser_Put(&out, "", PortugueseParser_In(b, U"ie") ? "j~" : "w~");
				} else {
					PortugueseParser_Put(&out, "", b == U'i' ? "j" : "w");
				}
				i++;
				continue;
			}
			// o and e after a tilde: the second half of ao ae oe
			if(PortugueseParser_In(b, U"oe") && PortugueseParser_In(prv, PortugueseParser_kTilde)) {
				PortugueseParser_Put(&out, "", b == U'o' ? "w~" : "j~");
				i++;
				continue;
			}
			bool post  = (st >= 0 && i > st) || (st < 0 && i == lastNuc && n > 1);
			bool final = wordEnd && i == lastNuc && PortugueseParser_AtEnd(W, i);
			if(post && PortugueseParser_In(c, U"eo") && PortugueseParser_V(W, i + 1) && (i + 2 == n || (i + 3 == n && PortugueseParser_At(W, n - 1) == U's'))) {
				final = true;
			}
			bool nas = PortugueseParser_In(c, PortugueseParser_kTilde) || PortugueseParser_NasalCoda(W, i) ||
				   (stressed && PortugueseParser_In(nx, U"mn") && i + 2 < n && (PortugueseParser_V(W, i + 2) || PortugueseParser_At(W, i + 2) == U'h'));
			if(nas) {
				static const char* const kNas[] = {"a~", "e~", "i~", "o~", "u~"};
				const char32_t*		 order	= U"aeiou";
				int32_t			 k	= 0;
				while(order[k] != b) {
					k++;
				}
				PortugueseParser_VPut(&C, kNas[k], i);
				int32_t j = i + 1;
				if(PortugueseParser_NasalCoda(W, i)) {
					// final -am -em -ens are nasal diphthongs
					if(PortugueseParser_AtEnd(W, j)) {
						if(b == U'a' && PortugueseParser_At(W, j) == U'm') {
							PortugueseParser_Put(&out, "", "w~");
						} else if(b == U'e') {
							PortugueseParser_Put(&out, "", "j~");
						}
					}
					i = j + 1;
				} else {
					i++;
				}
				continue;
			}
			if(b == U'e') {
				if(c == U'é') {
					PortugueseParser_VPut(&C, "E", i);
				} else if(c == U'ê') {
					PortugueseParser_VPut(&C, "e", i);
				} else if(n == 1 || (final && !stressed)) {
					PortugueseParser_VPut(&C, "i", i);
				} else {
					PortugueseParser_VPut(&C, PortugueseParser_OpenMid(W, i, stressed) ? "E" : "e", i);
				}
			} else if(b == U'o') {
				if(c == U'ó') {
					PortugueseParser_VPut(&C, "O", i);
				} else if(c == U'ô') {
					PortugueseParser_VPut(&C, "o", i);
				} else if(final && !stressed) {
					PortugueseParser_VPut(&C, "u", i);
				} else {
					PortugueseParser_VPut(&C, PortugueseParser_OpenMid(W, i, stressed) ? "O" : "o", i);
				}
			} else {
				PortugueseParser_VPut(&C, b == U'a' ? "a" : b == U'i' ? "i"
										      : "u",
						      i);
			}
			i++;
			continue;
		}
		// doubled letter (loans) is said once, rr & ss have their own rules
		if(c == prv && c != U'r' && c != U's') {
			i++;
			continue;
		}
		switch(c) {
			case U'b':
				PortugueseParser_Put(&out, "", "b");
				break;
			case U'c':
				if(nx == U'h') {
					PortugueseParser_Put(&out, "", "S");
					i++;
				} else {
					PortugueseParser_Put(&out, "", PortugueseParser_In(nx, PortugueseParser_kFront) ? "s" : "k");
				}
				break;
			case U'ç':
				PortugueseParser_Put(&out, "", "s");
				break;
			case U'd':
				PortugueseParser_Put(&out, "", PortugueseParser_NextIsI(&C, i + 1) ? "dZ" : "d");
				PortugueseParser_Epenthesis(&out, nx, U"rl");
				if(nx == 0) {
					PortugueseParser_Put(&out, "", "i");
				}
				break;
			case U'f':
				PortugueseParser_Put(&out, "", "f");
				break;
			case U'g':
				if(PortugueseParser_In(nx, PortugueseParser_kFront)) {
					PortugueseParser_Put(&out, "", "Z");
				} else {
					PortugueseParser_Put(&out, "", "g");
					PortugueseParser_Epenthesis(&out, nx, U"rlu");
				}
				break;
			case U'j':
				PortugueseParser_Put(&out, "", "Z");
				break;
			case U'k':
			case U'q':
				PortugueseParser_Put(&out, "", "k");
				break;
			case U'l':
				if(nx == U'h') {
					PortugueseParser_Put(&out, "", "L");
					i++;
				} else {
					PortugueseParser_Put(&out, "", PortugueseParser_In(nx, PortugueseParser_kVow) ? "l" : "w");
				}
				break;
			case U'm':
				PortugueseParser_Put(&out, "", "m");
				break;
			case U'n':
				if(nx == U'h') {
					PortugueseParser_Put(&out, "", "J");
					i++;
				} else {
					PortugueseParser_Put(&out, "", "n");
				}
				break;
			case U'p':
				if(nx == U'h') {
					PortugueseParser_Put(&out, "", "f");
					i++;
				} else {
					PortugueseParser_Put(&out, "", "p");
					PortugueseParser_Epenthesis(&out, nx, U"rlh");
				}
				break;
			case U'r':
				if(nx == U'r') {
					PortugueseParser_Put(&out, "", "x");
					i++;
				} else {
					// strong r at the word start and after n l s, a tap elsewhere including the coda
					PortugueseParser_Put(&out, "", i == 0 || PortugueseParser_In(prv, U"nls") ? "x" : "r");
				}
				break;
			case U's':
				if(nx == U's' || nx == U'ç') {
					PortugueseParser_Put(&out, "", "s");
					i++;
				} else if(nx == U'h') {
					PortugueseParser_Put(&out, "", "S");
					i++;
				} else if(nx == U'c' && PortugueseParser_In(PortugueseParser_At(W, i + 2), PortugueseParser_kFront)) {
					PortugueseParser_Put(&out, "", "s");
					i++;
				} else if(i == 0) {
					PortugueseParser_Put(&out, "", "s");
				} else if((PortugueseParser_In(prv, PortugueseParser_kVow) && PortugueseParser_In(nx, PortugueseParser_kVow)) || PortugueseParser_In(nx, U"bdgvzjlmnr")) {
					PortugueseParser_Put(&out, "", "z");
				} else {
					PortugueseParser_Put(&out, "", "s");
				}
				break;
			case U't':
				if(nx == U'c' && PortugueseParser_At(W, i + 2) == U'h') {
					PortugueseParser_Put(&out, "", "tS");
					i += 2;
				} else {
					PortugueseParser_Put(&out, "", PortugueseParser_NextIsI(&C, i + 1) ? "tS" : "t");
					PortugueseParser_Epenthesis(&out, nx, U"rlh");
				}
				break;
			case U'v':
				PortugueseParser_Put(&out, "", "v");
				break;
			case U'w':
				PortugueseParser_Put(&out, "", "w");
				break;
			case U'x':
				if(PortugueseParser_InList(w, n, PortugueseParser_kXKs)) {
					PortugueseParser_Put(&out, "", "k");
					PortugueseParser_Put(&out, "", "s");
				} else if(PortugueseParser_InList(w, n, PortugueseParser_kXS)) {
					PortugueseParser_Put(&out, "", "s");
				} else if(PortugueseParser_InList(w, n, PortugueseParser_kXZ) || (prv == U'e' && i == 1 && PortugueseParser_In(nx, PortugueseParser_kVow))) {
					PortugueseParser_Put(&out, "", "z"); // exato
				} else if(i == 0) {
					PortugueseParser_Put(&out, "", "S");
				} else if(PortugueseParser_In(prv, U"eê") && nx != 0 && !PortugueseParser_In(nx, PortugueseParser_kVow)) {
					PortugueseParser_Put(&out, "", "s"); // extra, excesso
					if(nx == U'c' && PortugueseParser_In(PortugueseParser_At(W, i + 2), U"eié")) {
						i++;
					}
				} else if(nx == 0) {
					PortugueseParser_Put(&out, "", "k");
					PortugueseParser_Put(&out, "", "s");
				} else {
					PortugueseParser_Put(&out, "", "S");
				}
				break;
			case U'y':
				PortugueseParser_VPut(&C, "i", i);
				break;
			case U'z':
				PortugueseParser_Put(&out, "", nx == 0 ? "s" : "z");
				break;
			default:
				break; // h and anything unknown is silent
		}
		i++;
	}
	arrfree(glide);
	return out;
}

static bool PortugueseParser_Is(const char* b, const char* name) {
	return strcmp(b, name) == 0;
}

static bool PortugueseParser_IsVowelPhone(const char* p) {
	const char* b = p[0] == '\'' ? p + 1 : p;
	return PortugueseParser_Is(b, "a") || PortugueseParser_Is(b, "e") || PortugueseParser_Is(b, "E") || PortugueseParser_Is(b, "i") ||
	       PortugueseParser_Is(b, "o") || PortugueseParser_Is(b, "O") || PortugueseParser_Is(b, "u") ||
	       (strlen(b) == 2 && b[1] == '~' && b[0] != 'j' && b[0] != 'w');
}

// reduced is the unstressed final vowel
typedef struct PortugueseParser_Map {
	const char* name;
	int16_t	    a, b;
} PortugueseParser_Map;

static void PortugueseParser_PhoneIds(const char* p, bool reduced, int16_t** ids) {
	const char*			  b	 = p[0] == '\'' ? p + 1 : p;
	static const PortugueseParser_Map kMap[] = {
	    {"a", _PT_AA_, -1}, {"e", _PT_EY_, -1}, {"E", _PT_EH_, -1}, {"i", _PT_IY_, -1}, {"o", _PT_OW_, -1}, {"O", _PT_AO_, -1}, {"u", _PT_UW_, -1}, {"a~", _PT_AXN_, -1}, {"e~", _PT_EYN_, -1}, {"i~", _PT_IYN_, -1}, {"o~", _PT_OWN_, -1}, {"u~", _PT_UWN_, -1}, {"j", _Y_, -1}, {"w", _W_, -1}, {"j~", _PT_YN_, -1}, {"w~", _PT_WN_, -1}, {"S", _SH_, -1}, {"Z", _ZH_, -1}, {"tS", _CH_, -1}, {"dZ", _JH_, -1}, {"r", _PT_DX_, -1}, {"x", _PT_KH_, -1}, {"L", _L_, _Y_}, {"J", _N_, _Y_}, {"b", _B_, -1}, {"d", _D_, -1}, {"f", _F_, -1}, {"g", _G_, -1}, {"k", _K_, -1}, {"l", _L_, -1}, {"m", _M_, -1}, {"n", _N_, -1}, {"p", _P_, -1}, {"s", _S_, -1}, {"t", _T_, -1}, {"v", _V_, -1}, {"z", _Z_, -1}};
	if(reduced) {
		if(PortugueseParser_Is(b, "a")) {
			arrput(*ids, _PT_AX_);
			return;
		}
		if(PortugueseParser_Is(b, "i")) {
			arrput(*ids, _PT_IH_);
			return;
		}
		if(PortugueseParser_Is(b, "u")) {
			arrput(*ids, _PT_UH_);
			return;
		}
	}
	for(size_t k = 0; k < sizeof(kMap) / sizeof(kMap[0]); k++) {
		const PortugueseParser_Map* m = &kMap[k];
		if(PortugueseParser_Is(b, m->name)) {
			arrput(*ids, m->a);
			if(m->b >= 0) {
				arrput(*ids, m->b);
			}
			return;
		}
	}
}

static bool PortugueseParser_IsObstruent(int16_t id) {
	return id == _P_ || id == _B_ || id == _T_ || id == _D_ || id == _K_ || id == _G_ || id == _F_ || id == _V_;
}
PortugueseParser_Phone* PortugueseParser_WordToPhones(const char32_t* w, int32_t n) {
	// adverbs in -mente keep the vowels of their adjective, stress moves to mente
	if(n > 7 && PortugueseParser_EndsWith(w, n, U"mente")) {
		int32_t stemN = n - 5;
		bool	hasV  = false;
		for(int32_t k = 0; k < stemN; k++) {
			hasV = hasV || PortugueseParser_In(w[k], PortugueseParser_kVow);
		}
		if(hasV) {
			PortugueseParser_Phone* out = PortugueseParser_Phones(w, stemN, false);
			for(int32_t k = 0; k < (int32_t)arrlen(out); k++) {
				if(out[k].s[0] == '\'') {
					memmove(out[k].s, out[k].s + 1, sizeof(out[k].s) - 1);
				}
			}
			if(arrlen(out) > 0 && PortugueseParser_Is(arrlast(out).s, "s")) {
				arrlast(out).s[0] = 'z'; // voiced before m
			}
			PortugueseParser_Phone* mente = PortugueseParser_Phones(U"mente", 5, true);
			for(int32_t k = 0; k < (int32_t)arrlen(mente); k++) {
				arrput(out, mente[k]);
			}
			arrfree(mente);
			return out;
		}
	}
	return PortugueseParser_Phones(w, n, true);
}

void PortugueseParser_AppendWord(PhonemeToken** tokens, const char* word, size_t len) {
	char32_t*	     w	   = NULL;
	const unsigned char* bytes = (const unsigned char*)word;
	for(size_t i = 0; i < len;) {
		char32_t c = Helpers_Utf8Decode(bytes, len, &i);
		if(c >= U'A' && c <= U'Z') {
			c += 32;
		} else if(c >= 0xC0 && c <= 0xDE && c != 0xD7) {
			c += 32; // Latin-1 capitals
		}
		if(c != U'\'') {
			arrput(w, c);
		}
	}
	int32_t			n      = (int32_t)arrlen(w);
	PortugueseParser_Phone* phones = PortugueseParser_WordToPhones(w, n);
	int32_t			count  = (int32_t)arrlen(phones);
	if(count == 0) {
		arrfree(w);
		arrfree(phones);
		return;
	}
	const bool content = !PortugueseParser_InList(w, n, PortugueseParser_kClitics);
	arrfree(w);

	// the last vowel is reduced when unstressed, a to schwa, i and u to lax
	int32_t lastV = -1;
	for(int32_t k = 0; k < count; k++) {
		if(PortugueseParser_IsVowelPhone(phones[k].s)) {
			lastV = k;
		}
	}

	int16_t* ids	 = NULL;
	int64_t* ctrl	 = NULL;
	bool*	 nucleus = NULL;
	for(int32_t k = 0; k < count; k++) {
		size_t start = arrlenu(ids);
		bool   v     = PortugueseParser_IsVowelPhone(phones[k].s);
		bool   st    = phones[k].s[0] == '\'';
		PortugueseParser_PhoneIds(phones[k].s, v && !st && k == lastV, &ids);
		for(size_t m = start; m < arrlenu(ids); m++) {
			arrput(ctrl, st && content ? kPrimaryStress : 0);
			arrput(nucleus, v);
		}
	}
	arrfree(phones);
	int32_t idN = (int32_t)arrlen(ids);
	if(idN == 0) {
		arrfree(ids);
		arrfree(ctrl);
		arrfree(nucleus);
		return;
	}

	// syllable starts by maximal onset, one consonant, or obstruent plus l or tap
	int32_t prevNuc = -1;
	for(int32_t k = 0; k < idN; k++) {
		if(!nucleus[(size_t)k]) {
			continue;
		}
		int32_t start = k;
		if(prevNuc < 0) {
			start = 0;
		} else if(k - prevNuc > 1) {
			start	      = k - 1;
			int16_t onset = ids[(size_t)k - 1];
			if(k - prevNuc > 2 && (onset == _L_ || onset == _PT_DX_) && PortugueseParser_IsObstruent(ids[(size_t)k - 2])) {
				start = k - 2;
			}
		}
		ctrl[(size_t)start] |= kSyllable_Start;
		prevNuc = k;
	}
	ctrl[0] |= kWord_Start | (content ? kContent_Word : 0);
	for(int32_t k = 0; k < idN; k++) {
		PhonemeToken tok;
		memset(&tok, 0, sizeof(tok));
		tok.Phon = ids[k];
		tok.Ctrl = ctrl[k] | kPortugueseWord;
		arrput(*tokens, tok);
	}
	arrfree(ids);
	arrfree(ctrl);
	arrfree(nucleus);
}
