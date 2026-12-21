#include "../include/PortugueseParser.hpp"
#include "../include/JapaneseParser.hpp"
#include "../include/PhonemeDefs.h"

namespace KonTalk {

	namespace {
		const char32_t* const kVow   = U"aeiouáéíóúâêôãõàü";
		const char32_t* const kAcute = U"áéíóúâêô"; // acute and circumflex win over tilde
		const char32_t* const kTilde = U"ãõ";
		const char32_t* const kFront = U"eiéíê";

		// articles, prepositions, clitic pronouns, conjunctions
		const char32_t* const kClitics =
		    U" o a os as de do da dos das em no na nos nas e que se me te lhe lhes por pelo pela pelos pelas "
		    U"pra pro para com sem mas ou nem um uma ao aos à às num numa dum duma ";

		// stressed e/o quality the ending rules get wrong, kept short so there is no dictionary
		const char32_t* const kOpen =
		    U" ela elas dela delas nela nelas aquela aquelas daquela naquela esta essa deve devem leve breve dez "
		    U"peça começa começam ideia ideias assembleia europeia plateia geleia coreia eram era disseram fizeram "
		    U"tiveram estiveram puderam quiseram souberam vieram trouxeram houveram tiver estiver puder quiser "
		    U"souber fizer disser trouxer couber houver tivesse estivesse pudesse quisesse soubesse fizesse "
		    U"dissesse trouxesse houvesse tivessem estivessem pudessem quisessem soubessem fizessem dissessem "
		    U"pedra quer qualquer mulher colher sete pé fé época perto certo certa festa resto porta portas morte "
		    U"forte corte forma nossa nosso nossos nossas sol olhos novos povos jogos corpos fogos ovos porcos "
		    U"mortos postos deram der sequer peço olha redor major ";
		const char32_t* const kClosed =
		    U" ele eles dele deles nele neles aquele aqueles daquele naquele este estes deste destes neste nestes "
		    U"esse esses desse desses nesse nesses mesmo mesma mesmos mesmas cabelo cabelos planeta emprego "
		    U"prometo governo conselho chega medo segredo dedo cedo selo garoto garota garotos garotas jogo fogo "
		    U"corpo boca força acordo esposa povo novo todo toda todos todas sobre sob conosco escolha olho bolso "
		    U"gosto rosto ovo porco morto posto foram fosse fossem fome nome homem homens cerca verde esquerda "
		    U"perda termos termo estrela estrelas gelo dedos preto parede doce moça bolo bolsa forças porra desde "
		    U"vezes erro hoje porque serem ";

		// x between vowels that is [ks], [s] or [z] instead of the default [S]
		const char32_t* const kXKs =
		    U" táxi taxi sexo fixo fixa fixar tóxico tóxica nexo anexo reflexo complexo complexa axila oxigênio "
		    U"boxe látex léxico máximo maxila paradoxo ortodoxo ortodoxa flexível sexual sexy tórax intoxicar "
		    U"duplex xérox fax ";
		const char32_t* const kXS =
		    U" próximo próxima próximos próximas máximo máxima auxílio auxiliar trouxe trouxer trouxeram sintaxe "
		    U"expor ";
		const char32_t* const kXZ = U" exame exemplo existir exato exata exército êxito ";

		bool In(char32_t c, const char32_t* set) {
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

		bool InList(const std::u32string& w, const char32_t* list) {
			return std::u32string(list).find(U" " + w + U" ") != std::u32string::npos;
		}

		bool EndsWith(const std::u32string& w, const char32_t* end) {
			std::u32string e(end);
			return w.size() >= e.size() && w.compare(w.size() - e.size(), e.size(), e) == 0;
		}

		char32_t Base(char32_t c) {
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

		struct Word {
			const std::u32string& w;
			int32_t		      n;

			char32_t At(int32_t i) const {
				return (i >= 0 && i < n) ? w[(size_t)i] : 0;
			}
			bool V(int32_t i) const {
				return In(At(i), kVow);
			}
			// letter after i is last one, or last before a final s
			bool AtEnd(int32_t i) const {
				return i == n - 1 || (i == n - 2 && w[(size_t)n - 1] == U's');
			}
		};

		// falling diphthong i/u and u in qu/gu are glides
		std::vector<bool> Glides(const Word& W) {
			std::vector<bool> glide((size_t)W.n, false);
			for(int32_t i = 0; i < W.n; i++) {
				char32_t c = W.At(i);
				if(!In(c, kVow)) {
					continue;
				}
				if(In(c, U"uü") && i > 0 && In(W.At(i - 1), U"qg") && W.V(i + 1)) {
					glide[(size_t)i] = true;
					continue;
				}
				if(!In(c, U"iu") || i == 0 || !W.V(i - 1) || glide[(size_t)i - 1]) {
					continue;
				}
				char32_t prev = W.At(i - 1), nxt = W.At(i + 1), nxt2 = W.At(i + 2);
				// rainha, cair, raiz, ruim, ainda, juiz
				if(nxt == U'n' && nxt2 == U'h') {
					continue;
				}
				if(In(nxt, U"mnrlz") && (nxt2 == 0 || (!In(nxt2, kVow) && nxt2 != U'h' && nxt2 != nxt))) {
					if(!(c == U'u' && nxt == U'i')) {
						continue;
					}
				}
				// same vowel twice is two syllables (xiita)
				if(Base(prev) == c) {
					continue;
				}
				// the final u glides
				if(c == U'i' && nxt == U'u' && i + 2 == W.n) {
					continue;
				}
				glide[(size_t)i] = true;
			}
			return glide;
		}

		int32_t StressIndex(const Word& W, const std::vector<int32_t>& nuc) {
			if(nuc.empty()) {
				return -1;
			}
			for(const char32_t* marks : {kAcute, kTilde}) {
				for(int32_t i : nuc) {
					if(In(W.At(i), marks)) {
						return i;
					}
				}
			}
			if(nuc.size() == 1) {
				return nuc[0];
			}
			const std::u32string& w	  = W.w;
			char32_t	      end = W.At(W.n - 1);
			if(In(end, U"rlzx") || end == U'n') {
				return nuc.back();
			}
			for(const char32_t* e : {U"im", U"om", U"um", U"ins", U"ons", U"uns"}) {
				if(EndsWith(w, e)) {
					return nuc.back();
				}
			}
			if(In(end, U"iu") || (end == U's' && W.n > 1 && In(W.At(W.n - 2), U"iu"))) {
				return nuc.back();
			}
			return nuc[nuc.size() - 2];
		}

		// vowel at i closed by m/n that is not before a vowel or h
		bool NasalCoda(const Word& W, int32_t i) {
			int32_t j = i + 1;
			if(!In(W.At(j), U"mn")) {
				return false;
			}
			return j + 1 >= W.n || (!W.V(j + 1) && W.At(j + 1) != U'h');
		}

		struct Ending {
			const char32_t* rest;
			bool		open;
		};

		// stressed e/o quality from the word ending (Vecchietti tables 3.4-3.9), true = open
		bool OpenMid(const Word& W, int32_t i, bool stressed) {
			const std::u32string& w	   = W.w;
			char32_t	      c	   = W.At(i);
			std::u32string	      rest = w.substr((size_t)i + 1);
			if(!stressed) {
				return false;
			}
			if(InList(w, kOpen)) {
				return true;
			}
			if(InList(w, kClosed)) {
				return false;
			}
			bool lCoda = !rest.empty() && rest[0] == U'l' && (rest.size() == 1 || !In(rest[1], kVow)) &&
				     (rest.size() < 2 || rest[1] != U'h');
			if(c == U'e') {
				if(lCoda) {
					return true; // papel, selva
				}
				static const Ending kE[] = {
				    {U"rra", 1}, {U"ne", 0},   {U"me", 0},   {U"la", 1},   {U"lo", 1},	  {U"ssa", 1},	{U"sso", 1},
				    {U"sse", 0}, {U"sa", 0},   {U"so", 0},   {U"za", 0},   {U"sos", 0},   {U"r", 0},	{U"sta", 1},
				    {U"ste", 1}, {U"sto", 1},  {U"ce", 1},   {U"sce", 1},  {U"ja", 0},	  {U"jo", 0},	{U"jas", 0},
				    {U"jos", 0}, {U"jam", 0},  {U"da", 0},   {U"do", 0},   {U"sma", 0},   {U"smo", 0},	{U"smas", 0},
				    {U"smos", 0}, {U"lha", 0}, {U"lho", 0},  {U"lhas", 0}, {U"lhos", 0},  {U"vo", 0},	{U"ça", 0},
				    {U"ço", 0},	 {U"ços", 0},  {U"gra", 0},  {U"gro", 0},  {U"sas", 0},	  {U"ses", 0},	{U"xta", 0},
				    {U"xto", 0}, {U"de", 1},   {U"to", 1},   {U"tos", 1},  {U"ram", 0},	  {U"ta", 1},	{U"tas", 1},
				    {U"te", 1},	 {U"z", 0},    {U"u", 0},    {U"us", 0},   {U"i", 0},	  {U"ve", 0}};
				for(const Ending& e : kE) {
					if(rest == e.rest) {
						std::u32string head = w.substr(0, (size_t)i);
						if((head == U"p" || head == U"mod") && (rest == U"la" || rest == U"lo")) {
							return false; // pela, pelo, modelo
						}
						if(w == U"velho" || w == U"velha" || w == U"velhos" || w == U"velhas") {
							return true;
						}
						return e.open;
					}
				}
				if(rest.size() >= 2 && rest[0] == U'r' && !In(rest[1], kVow)) {
					return true; // aberto, conversa
				}
				return !(rest.size() >= 1 && rest[0] == U'i');
			}
			if(c == U'o') {
				if(lCoda) {
					return w != U"gol"; // sol, futebol
				}
				if(!rest.empty() && (rest[0] == U'u' || rest[0] == U'i')) {
					return false; // ou, oito
				}
				if(InList(w, U" maior maiores menor menores pior piores suor melhor melhores ")) {
					return true;
				}
				static const Ending kO[] = {
				    {U"a", 0},	 {U"as", 0},  {U"so", 0},  {U"sa", 1},	{U"sas", 1}, {U"sos", 1}, {U"r", 0},
				    {U"z", 1},	 {U"rre", 1}, {U"res", 0}, {U"bre", 1}, {U"bra", 1}, {U"ssa", 1}, {U"sse", 1},
				    {U"sso", 1}, {U"la", 1},  {U"te", 1},  {U"rno", 0}, {U"rro", 0}, {U"ço", 0},  {U"lha", 0},
				    {U"lho", 0}, {U"sto", 0}};
				for(const Ending& e : kO) {
					if(rest == e.rest) {
						return w == U"arroz" ? false : e.open;
					}
				}
				if((rest == U"ra" || rest == U"ras") && i > 0 &&
				   (In(W.At(i - 1), U"dr") || (i >= 2 && W.At(i - 2) == U's' && W.At(i - 1) == U's'))) {
					return false; // professora, pintora
				}
				return true; // sorte, reforma, and the default
			}
			return false;
		}

		std::vector<std::string> Phones(const std::u32string& w, bool wordEnd) {
			Word		     W{w, (int32_t)w.size()};
			const int32_t	     n	   = W.n;
			std::vector<bool>    glide = Glides(W);
			std::vector<int32_t> nuc;
			for(int32_t i = 0; i < n; i++) {
				if(In(W.At(i), kVow) && !glide[(size_t)i]) {
					nuc.push_back(i);
				}
			}
			int32_t st = InList(w, kClitics) ? -1 : StressIndex(W, nuc);
			int32_t lastNuc = nuc.empty() ? -1 : nuc.back();

			std::vector<std::string> out;
			auto			 V = [&](const char* ph, int32_t i) {
				out.push_back(std::string(i == st ? "'" : "") + ph);
			};
			// the letter at j sounds like [i]: i, or a final unstressed e
			auto nextIsI = [&](int32_t j) {
				char32_t c = W.At(j);
				if(c == 0) {
					return false;
				}
				if(In(c, U"ií")) {
					return true;
				}
				if(c == U'e' && wordEnd && j != st && W.AtEnd(j)) {
					return j == lastNuc;
				}
				return c == U'e' && st >= 0 && j > st && W.V(j + 1) && (j + 2 == n || (j + 3 == n && W.At(n - 1) == U's'));
			};

			for(int32_t i = 0; i < n;) {
				char32_t c = W.At(i), nx = W.At(i + 1), prv = W.At(i - 1);
				bool	 stressed = i == st;
				if(In(c, kVow)) {
					char32_t b = Base(c);
					if(glide[(size_t)i]) {
						if(In(c, U"uü") && In(prv, U"qg")) {
							if(!(In(nx, kFront) && c != U'ü')) {
								out.push_back("w");
							}
						} else if(In(prv, kTilde) || (!out.empty() && out.back().back() == '~')) {
							out.push_back(In(b, U"ie") ? "j~" : "w~");
						} else {
							out.push_back(b == U'i' ? "j" : "w");
						}
						i++;
						continue;
					}
					// o and e after a tilde: the second half of ao ae oe
					if(In(b, U"oe") && In(prv, kTilde)) {
						out.push_back(b == U'o' ? "w~" : "j~");
						i++;
						continue;
					}
					bool post  = (st >= 0 && i > st) || (st < 0 && i == lastNuc && n > 1);
					bool final = wordEnd && i == lastNuc && W.AtEnd(i);
					if(post && In(c, U"eo") && W.V(i + 1) && (i + 2 == n || (i + 3 == n && W.At(n - 1) == U's'))) {
						final = true;
					}
					bool nas = In(c, kTilde) || NasalCoda(W, i) ||
						   (stressed && In(nx, U"mn") && i + 2 < n && (W.V(i + 2) || W.At(i + 2) == U'h'));
					if(nas) {
						static const char* kNas[] = {"a~", "e~", "i~", "o~", "u~"};
						const char32_t*	   order  = U"aeiou";
						int32_t		   k	  = 0;
						while(order[k] != b) {
							k++;
						}
						V(kNas[k], i);
						int32_t j = i + 1;
						if(NasalCoda(W, i)) {
							// final -am -em -ens are nasal diphthongs
							if(W.AtEnd(j)) {
								if(b == U'a' && W.At(j) == U'm') {
									out.push_back("w~");
								} else if(b == U'e') {
									out.push_back("j~");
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
							V("E", i);
						} else if(c == U'ê') {
							V("e", i);
						} else if(n == 1 || (final && !stressed)) {
							V("i", i);
						} else {
							V(OpenMid(W, i, stressed) ? "E" : "e", i);
						}
					} else if(b == U'o') {
						if(c == U'ó') {
							V("O", i);
						} else if(c == U'ô') {
							V("o", i);
						} else if(final && !stressed) {
							V("u", i);
						} else {
							V(OpenMid(W, i, stressed) ? "O" : "o", i);
						}
					} else {
						V(b == U'a' ? "a" : b == U'i' ? "i" : "u", i);
					}
					i++;
					continue;
				}
				// doubled letter (loans) is said once, rr & ss have their own rules
				if(c == prv && c != U'r' && c != U's') {
					i++;
					continue;
				}
				// stop before another consonant gets epenthetic i, advogado, ritmo, apto
				auto epenthesis = [&](const char32_t* keep) {
					if(nx != 0 && !In(nx, kVow) && !In(nx, keep)) {
						out.push_back("i");
					}
				};
				switch(c) {
					case U'b':
						out.push_back("b");
						break;
					case U'c':
						if(nx == U'h') {
							out.push_back("S");
							i++;
						} else {
							out.push_back(In(nx, kFront) ? "s" : "k");
						}
						break;
					case U'ç':
						out.push_back("s");
						break;
					case U'd':
						out.push_back(nextIsI(i + 1) ? "dZ" : "d");
						epenthesis(U"rl");
						if(nx == 0) {
							out.push_back("i");
						}
						break;
					case U'f':
						out.push_back("f");
						break;
					case U'g':
						if(In(nx, kFront)) {
							out.push_back("Z");
						} else {
							out.push_back("g");
							epenthesis(U"rlu");
						}
						break;
					case U'j':
						out.push_back("Z");
						break;
					case U'k':
					case U'q':
						out.push_back("k");
						break;
					case U'l':
						if(nx == U'h') {
							out.push_back("L");
							i++;
						} else {
							out.push_back(In(nx, kVow) ? "l" : "w");
						}
						break;
					case U'm':
						out.push_back("m");
						break;
					case U'n':
						if(nx == U'h') {
							out.push_back("J");
							i++;
						} else {
							out.push_back("n");
						}
						break;
					case U'p':
						if(nx == U'h') {
							out.push_back("f");
							i++;
						} else {
							out.push_back("p");
							epenthesis(U"rlh");
						}
						break;
					case U'r':
						if(nx == U'r') {
							out.push_back("x");
							i++;
						} else {
							// strong r at the word start and after n l s, a tap elsewhere including the coda
							out.push_back(i == 0 || In(prv, U"nls") ? "x" : "r");
						}
						break;
					case U's':
						if(nx == U's' || nx == U'ç') {
							out.push_back("s");
							i++;
						} else if(nx == U'h') {
							out.push_back("S");
							i++;
						} else if(nx == U'c' && In(W.At(i + 2), kFront)) {
							out.push_back("s");
							i++;
						} else if(i == 0) {
							out.push_back("s");
						} else if((In(prv, kVow) && In(nx, kVow)) || In(nx, U"bdgvzjlmnr")) {
							out.push_back("z");
						} else {
							out.push_back("s");
						}
						break;
					case U't':
						if(nx == U'c' && W.At(i + 2) == U'h') {
							out.push_back("tS");
							i += 2;
						} else {
							out.push_back(nextIsI(i + 1) ? "tS" : "t");
							epenthesis(U"rlh");
						}
						break;
					case U'v':
						out.push_back("v");
						break;
					case U'w':
						out.push_back("w");
						break;
					case U'x':
						if(InList(w, kXKs)) {
							out.push_back("k");
							out.push_back("s");
						} else if(InList(w, kXS)) {
							out.push_back("s");
						} else if(InList(w, kXZ) || (prv == U'e' && i == 1 && In(nx, kVow))) {
							out.push_back("z"); // exato
						} else if(i == 0) {
							out.push_back("S");
						} else if(In(prv, U"eê") && nx != 0 && !In(nx, kVow)) {
							out.push_back("s"); // extra, excesso
							if(nx == U'c' && In(W.At(i + 2), U"eié")) {
								i++;
							}
						} else if(nx == 0) {
							out.push_back("k");
							out.push_back("s");
						} else {
							out.push_back("S");
						}
						break;
					case U'y':
						V("i", i);
						break;
					case U'z':
						out.push_back(nx == 0 ? "s" : "z");
						break;
					default:
						break; // h and anything unknown is silent
				}
				i++;
			}
			return out;
		}

		bool IsVowelPhone(const std::string& p) {
			std::string b = p[0] == '\'' ? p.substr(1) : p;
			return b == "a" || b == "e" || b == "E" || b == "i" || b == "o" || b == "O" || b == "u" ||
			       (b.size() == 2 && b[1] == '~' && b[0] != 'j' && b[0] != 'w');
		}

		// reduced is the unstressed final vowel
		void PhoneIds(const std::string& p, bool reduced, std::vector<int16_t>& ids) {
			std::string b = p[0] == '\'' ? p.substr(1) : p;
			struct Map {
				const char* name;
				int16_t	    a, b;
			};
			static const Map kMap[] = {
			    {"a", _PT_AA_, -1},	   {"e", _PT_EY_, -1},	 {"E", _PT_EH_, -1},   {"i", _PT_IY_, -1},	{"o", _PT_OW_, -1},
			    {"O", _PT_AO_, -1},	   {"u", _PT_UW_, -1},	 {"a~", _PT_AXN_, -1}, {"e~", _PT_EYN_, -1}, {"i~", _PT_IYN_, -1},
			    {"o~", _PT_OWN_, -1}, {"u~", _PT_UWN_, -1}, {"j", _Y_, -1},	       {"w", _W_, -1},	      {"j~", _PT_YN_, -1},
			    {"w~", _PT_WN_, -1},  {"S", _SH_, -1},	 {"Z", _ZH_, -1},      {"tS", _CH_, -1},      {"dZ", _JH_, -1},
			    {"r", _PT_DX_, -1},	   {"x", _PT_KH_, -1},	 {"L", _L_, _Y_},      {"J", _N_, _Y_},	      {"b", _B_, -1},
			    {"d", _D_, -1},	   {"f", _F_, -1},	 {"g", _G_, -1},       {"k", _K_, -1},	      {"l", _L_, -1},
			    {"m", _M_, -1},	   {"n", _N_, -1},	 {"p", _P_, -1},       {"s", _S_, -1},	      {"t", _T_, -1},
			    {"v", _V_, -1},	   {"z", _Z_, -1}};
			if(reduced) {
				if(b == "a") {
					ids.push_back(_PT_AX_);
					return;
				}
				if(b == "i") {
					ids.push_back(_PT_IH_);
					return;
				}
				if(b == "u") {
					ids.push_back(_PT_UH_);
					return;
				}
			}
			for(const Map& m : kMap) {
				if(b == m.name) {
					ids.push_back(m.a);
					if(m.b >= 0) {
						ids.push_back(m.b);
					}
					return;
				}
			}
		}

		bool IsObstruent(int16_t id) {
			return id == _P_ || id == _B_ || id == _T_ || id == _D_ || id == _K_ || id == _G_ || id == _F_ || id == _V_;
		}
	} // namespace

	std::vector<std::string> PortugueseParser::WordToPhones(const std::u32string& w) {
		// adverbs in -mente keep the vowels of their adjective, stress moves to mente
		if(w.size() > 7 && EndsWith(w, U"mente")) {
			std::u32string stem = w.substr(0, w.size() - 5);
			bool	       hasV = false;
			for(char32_t c : stem) {
				hasV = hasV || In(c, kVow);
			}
			if(hasV) {
				std::vector<std::string> out = Phones(stem, false);
				for(std::string& p : out) {
					if(p[0] == '\'') {
						p = p.substr(1);
					}
				}
				if(!out.empty() && out.back() == "s") {
					out.back() = "z"; // voiced before m
				}
				std::vector<std::string> mente = Phones(U"mente", true);
				out.insert(out.end(), mente.begin(), mente.end());
				return out;
			}
		}
		return Phones(w, true);
	}

	void PortugueseParser::AppendWord(std::vector<PhonemeToken>& tokens, const std::string& word) {
		std::u32string w;
		const auto*    bytes = reinterpret_cast<const unsigned char*>(word.data());
		for(size_t i = 0; i < word.size();) {
			char32_t c = JapaneseParser::Utf8Decode(bytes, word.size(), i);
			if(c >= U'A' && c <= U'Z') {
				c += 32;
			} else if(c >= 0xC0 && c <= 0xDE && c != 0xD7) {
				c += 32; // Latin-1 capitals
			}
			if(c != U'\'') {
				w.push_back(c);
			}
		}
		std::vector<std::string> phones = WordToPhones(w);
		if(phones.empty()) {
			return;
		}
		const bool content = !InList(w, kClitics);

		// the last vowel is reduced when unstressed, a to schwa, i and u to lax
		int32_t lastV = -1;
		for(size_t k = 0; k < phones.size(); k++) {
			if(IsVowelPhone(phones[k])) {
				lastV = (int32_t)k;
			}
		}

		std::vector<int16_t> ids;
		std::vector<int64_t> ctrl;
		std::vector<bool>    nucleus;
		for(size_t k = 0; k < phones.size(); k++) {
			size_t start = ids.size();
			bool   v     = IsVowelPhone(phones[k]);
			bool   st    = phones[k][0] == '\'';
			PhoneIds(phones[k], v && !st && (int32_t)k == lastV, ids);
			for(size_t m = start; m < ids.size(); m++) {
				ctrl.push_back(st && content ? kPrimaryStress : 0);
				nucleus.push_back(v);
			}
		}
		if(ids.empty()) {
			return;
		}

		// syllable starts by maximal onset, one consonant, or obstruent plus l or tap
		int32_t prevNuc = -1;
		for(int32_t k = 0; k < (int32_t)ids.size(); k++) {
			if(!nucleus[(size_t)k]) {
				continue;
			}
			int32_t start = k;
			if(prevNuc < 0) {
				start = 0;
			} else if(k - prevNuc > 1) {
				start = k - 1;
				int16_t onset = ids[(size_t)k - 1];
				if(k - prevNuc > 2 && (onset == _L_ || onset == _PT_DX_) && IsObstruent(ids[(size_t)k - 2])) {
					start = k - 2;
				}
			}
			ctrl[(size_t)start] |= kSyllable_Start;
			prevNuc = k;
		}
		ctrl[0] |= kWord_Start | (content ? kContent_Word : 0);
		for(size_t k = 0; k < ids.size(); k++) {
			PhonemeToken tok{};
			tok.Phon = ids[k];
			tok.Ctrl = ctrl[k] | kPortugueseWord;
			tokens.push_back(tok);
		}
	}

} // namespace KonTalk
