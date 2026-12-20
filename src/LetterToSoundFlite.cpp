//  LetterToSoundFlite.cpp
//
//  Letter-to-sound fallback driven by the CMU flite decision-tree LTS model.
//
//  Adapted from the CMU flite speech synthesis system (festvox/flite v2.2),
//  files src/lexicon/cst_lts.c and include/cst_lts.h.
//  Copyright (c) 1999 Language Technologies Institute, Carnegie Mellon
//  University (author: Alan W Black). BSD-style permissive license; see
//  THIRD_PARTY_NOTICES.md.
//
//  Modifications (this port): rewritten in C++. flite's cst_val linked-list
//  output and its cst_alloc / cst_sprintf / cst_streq / cons_val utility layer
//  are replaced by std::string / std::vector; the model is read with portable
//  little-endian byte accesses instead of a struct memmove plus the
//  CST_BIG_ENDIAN byte swap; and the emitted phone symbols are mapped to this
//  project's PhonemeDefs ids (with a stress vector) instead of ARPAbet strings,
//  and the tables are read from the flite.lts asset instead of compiled in.

#include "../include/LetterToSoundFlite.hpp"
#include "../include/AssetArchive.h"
#include "../include/PhonemeDefs.hpp"

#include <cstring>
#include <string>
#include <vector>

namespace KonTalk {

	// Runtime rollback lever
	static bool s_fliteEnabled = true;

	namespace {

		// Tree geometry, matching flite's cmu_lts_rules init in lang/cmulex/cmu_lex.c.
		constexpr int	  kContextWindowSize = 4;
		constexpr int	  kStateBytes	     = 6;   // 2 value bytes + two 2-byte addresses
		constexpr uint8_t kEndOfRule	     = 255; // CST_LTS_EOR
		constexpr size_t  kLetterCount	     = 27;  // a-z and a sentinel
		constexpr size_t  kHeaderBytes	     = 4 + kLetterCount * 2;

		// flite.lts: "FLT1", 27 little-endian u16 first states per letter, NUL-terminated
		// phone names ended by an empty name, then the tree states to the end
		struct Model {
			const uint8_t*		 letters    = nullptr;
			const uint8_t*		 states	    = nullptr;
			size_t			 stateCount = 0;
			std::vector<const char*> phones;
		};

		Model LoadModel() {
			Model model;
			Asset asset = Asset_Find("flite.lts");
			if(asset.data == nullptr || asset.size < kHeaderBytes || std::memcmp(asset.data, "FLT1", 4) != 0) {
				return model;
			}
			size_t pos = kHeaderBytes;
			while(pos < asset.size && asset.data[pos] != 0) {
				const void* end = std::memchr(asset.data + pos, 0, asset.size - pos);
				if(end == nullptr) return Model();
				model.phones.push_back((const char*)asset.data + pos);
				pos = (size_t)((const uint8_t*)end - asset.data) + 1;
			}
			if(pos >= asset.size) return Model();
			model.letters	 = asset.data + 4;
			model.states	 = asset.data + pos + 1;
			model.stateCount = (asset.size - pos - 1) / kStateBytes;
			return model;
		}

		// A build without the asset falls back to the NRL rules
		const Model& GetModel() {
			static const Model model = LoadModel();
			return model;
		}

		// Walk the decision tree from `start`, following the true/false branch at
		// each state on the context value for that feature index, and return the
		// phone-table index stored at the leaf, or -1 on a malformed model.
		int ApplyModel(const Model& model, const uint8_t* vals, unsigned int start) {
			unsigned int addr = start;
			for(size_t steps = 0; steps < model.stateCount && addr < model.stateCount; steps++) {
				const uint8_t* st = model.states + addr * kStateBytes;
				if(st[0] == kEndOfRule) {
					return st[1] < model.phones.size() ? st[1] : -1;
				}
				if(st[0] > kContextWindowSize * 2) return -1;
				uint16_t qtrue	= (uint16_t)(st[2] | (st[3] << 8));
				uint16_t qfalse = (uint16_t)(st[4] | (st[5] << 8));
				addr		= (vals[st[0]] == st[1]) ? qtrue : qfalse;
			}
			return -1;
		}

		// Maps a flite base phone symbol (no stress digit) to a PhonemeDefs id.
		bool MapBasePhone(const std::string& base, uint8_t& id) {
			static constexpr struct {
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
			for(const auto& e : kMap) {
				if(base == e.name) {
					id = e.id;
					return true;
				}
			}
			return false;
		}

		// Maps one flite phone symbol (e.g. "aa1", "ax0", "b") to a PhonemeDefs id
		// and a stress level. flite only ever emits '0' (unstressed) or '1' (primary)
		bool MapPhone(const std::string& sym, uint8_t& id, uint8_t& stress) {
			stress		 = 0;
			std::string base = sym;
			if(!base.empty() && (base.back() == '0' || base.back() == '1')) {
				stress = (base.back() == '1') ? 1 : 0;
				base.pop_back();
			}
			if(base == "ah") {
				id = (stress == 1) ? (uint8_t)_AH_ : (uint8_t)_AX_;
				return true;
			}
			return MapBasePhone(base, id);
		}

		// Appends the phoneme(s) named by one phone-table symbol.
		void EmitPhone(const char* symbol, std::vector<uint8_t>& outPhons,
			       std::vector<uint8_t>& outStress) {
			const char* dash = strchr(symbol, '-');
			if(dash == nullptr) {
				uint8_t id = 0, stress = 0;
				if(MapPhone(symbol, id, stress)) {
					outPhons.push_back(id);
					outStress.push_back(stress);
				}
				return;
			}
			std::string parts[2] = {std::string(symbol, (size_t)(dash - symbol)),
						std::string(dash + 1)};
			for(const std::string& part : parts) {
				uint8_t id = 0, stress = 0;
				if(MapPhone(part, id, stress)) {
					outPhons.push_back(id);
					outStress.push_back(stress);
				}
			}
		}

		// Lowercase and keep a-z only
		void NormalizeWord(const std::string& word, std::string& out) {
			out.clear();
			out.reserve(word.size());
			for(char c : word) {
				if(c >= 'a' && c <= 'z') {
					out.push_back(c);
				} else if(c >= 'A' && c <= 'Z') {
					out.push_back((char)(c - 'A' + 'a'));
				}
			}
		}

	} // namespace

	bool LetterToSoundFlite::Convert(const std::string&    word,
					 std::vector<uint8_t>& phons,
					 std::vector<uint8_t>& stress) {
		phons.clear();
		stress.clear();

		const Model& model = GetModel();
		if(!s_fliteEnabled || model.stateCount == 0) {
			return false;
		}

		std::string w;
		NormalizeWord(word, w);
		if(w.empty()) {
			return false;
		}

		// Pad with a '#' word boundary and (context_window_size - 1) zero-context letters on each side
		const int   cw = kContextWindowSize;
		std::string fb;
		fb.reserve(w.size() + 2 * cw);
		fb.append((size_t)(cw - 1), '0');
		fb.push_back('#');
		fb += w;
		fb.push_back('#');
		fb.append((size_t)(cw - 1), '0');

		// Predict right-to-left
		std::vector<std::vector<std::string>> groups;
		for(int pos = cw + (int)w.size() - 1; fb[(size_t)pos] != '#'; pos--) {
			char c = fb[(size_t)pos];
			if(c < 'a' || c > 'z') {
				continue;
			}
			int index = (c - 'a') % 26;

			// Context feature values: cw letters to the left, then cw to the right,
			// then the single always-zero extra (POS) feature slot.
			uint8_t vals[cw * 2 + 1];
			for(int k = 0; k < cw; k++) {
				vals[k]	     = (uint8_t)fb[(size_t)(pos - cw + k)];
				vals[cw + k] = (uint8_t)fb[(size_t)(pos + 1 + k)];
			}
			vals[cw * 2] = 0;

			unsigned int start = (unsigned int)(model.letters[index * 2] | (model.letters[index * 2 + 1] << 8));
			int	     phone = ApplyModel(model, vals, start);
			if(phone < 0) return false;
			const char* symbol = model.phones[(size_t)phone];
			if(strcmp(symbol, "epsilon") == 0) {
				continue;
			}
			const char* dash = strchr(symbol, '-');
			if(dash != nullptr) {
				groups.push_back({std::string(symbol, (size_t)(dash - symbol)),
						  std::string(dash + 1)});
			} else {
				groups.push_back({std::string(symbol)});
			}
		}

		for(auto it = groups.rbegin(); it != groups.rend(); ++it) {
			for(const std::string& symbol : *it) {
				EmitPhone(symbol.c_str(), phons, stress);
			}
		}

		return !phons.empty();
	}

	void LetterToSoundFlite::SetEnabled(bool enabled) {
		s_fliteEnabled = enabled;
	}

	bool LetterToSoundFlite::Enabled() {
		return s_fliteEnabled;
	}

} // namespace KonTalk
