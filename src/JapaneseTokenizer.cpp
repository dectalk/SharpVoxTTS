#include "../include/JapaneseTokenizer.hpp"
#include <algorithm>
#include <climits>
#include "../include/AssetArchive.h"
#include "../include/JapaneseDict.h"
#include "../include/stb_ds.h"
#include "../include/JapaneseParser.hpp"

namespace KonTalk {

	static JapaneseDictState s_dict;

	static const uint32_t kMaxUnknownGroup = 24;

	bool JapaneseTokenizer::Init() {
		Asset dict = Asset_Find("japanese.dict");
		JapaneseDict_Init(&s_dict);
		return dict.data != nullptr && JapaneseDict_Load(&s_dict, dict.data, dict.size);
	}

	void JapaneseTokenizer::Shutdown() {
		JapaneseDict_Init(&s_dict);
	}

	bool JapaneseTokenizer::IsAvailable() {
		return JapaneseDict_IsLoaded(&s_dict);
	}

	namespace {
		struct Node {
			JapaneseDict_Entry  entry;
			uint32_t	    begin; // character positions
			uint32_t	    end;
			int32_t		    total;
			int32_t		    prev;
			bool		    unknown;
		};
	} // namespace

	std::vector<JapaneseWord> JapaneseTokenizer::Tokenize(const std::string& text) {
		std::vector<JapaneseWord> words;
		if(!JapaneseDict_IsLoaded(&s_dict) || text.empty()) {
			return words;
		}

		const uint8_t*	      bytes = reinterpret_cast<const uint8_t*>(text.data());
		std::vector<uint32_t> offset, keyOffset;
		std::vector<bool>     known;
		std::string	      key; // the text in dictionary character codes
		std::vector<JapaneseDict_CharClass> cls;
		for(size_t i = 0; i < text.size();) {
			offset.push_back((uint32_t)i);
			uint32_t cp = JapaneseParser::Utf8Decode(bytes, text.size(), i);
			cls.push_back(JapaneseDict_Classify(&s_dict, cp));
			keyOffset.push_back((uint32_t)key.size());
			uint8_t code[2];
			int32_t codeLen = JapaneseDict_EncodeChar(&s_dict, cp, code);
			key.append(reinterpret_cast<const char*>(code), codeLen);
			known.push_back(codeLen > 0);
		}
		const uint32_t n = (uint32_t)offset.size();
		offset.push_back((uint32_t)text.size());
		keyOffset.push_back((uint32_t)key.size());
		const uint8_t* keyBytes = reinterpret_cast<const uint8_t*>(key.data());

		std::vector<Node>		   nodes;
		std::vector<std::vector<int32_t>> ending(n + 1);
		Node bos;
		JapaneseDict_InitEntry(&bos.entry);
		bos.begin = bos.end = 0;
		bos.total	    = 0;
		bos.prev	    = -1;
		bos.unknown	    = false;
		nodes.push_back(bos);
		ending[0].push_back(0);

		auto columnOf = [&](int32_t node) -> uint16_t {
			return node == 0 ? JapaneseDict_BoundaryColumn(&s_dict) : JapaneseDict_Column(&s_dict, nodes[node].entry.context);
		};
		auto cheapestPrev = [&](uint32_t at, uint16_t row, int32_t& total) -> int32_t {
			int32_t best = -1;
			total	     = INT_MAX;
			for(size_t k = ending[at].size(); k-- > 0;) {
				int32_t p = ending[at][k];
				int32_t c = nodes[p].total + JapaneseDict_Connection(&s_dict, columnOf(p), row);
				if(c < total) {
					total = c;
					best  = p;
				}
			}
			return best;
		};

		JapaneseDict_Entry* found = NULL;
		for(uint32_t at = 0; at < n; at++) {
			if(ending[at].empty()) continue;
			bool any = false;

			auto add = [&](uint32_t end, bool unknown) {
				// cheapestPrev walks backwards, so the first listed reading wins a tie
				for(size_t k = arrlenu(found); k-- > 0;) {
					const auto& e = found[k];
					Node node;
					node.entry   = e;
					node.begin   = at;
					node.end     = end;
					node.unknown = unknown;
					node.prev    = cheapestPrev(at, JapaneseDict_Row(&s_dict, e.context), node.total);
					node.total += e.cost;
					ending[end].push_back((int32_t)nodes.size());
					nodes.push_back(node);
					any = true;
				}
			};

			for(uint32_t end = at + 1; end <= n && known[end - 1]; end++) {
				if(found) stbds_header(found)->length = 0;
				bool more = JapaneseDict_Find(&s_dict, keyBytes + keyOffset[at], keyOffset[end] - keyOffset[at], &found);
				add(end, false);
				if(!more) break;
			}

			const JapaneseDict_CharClass& c = cls[at];
			if(any && !c.invoke) continue;

			// unknown words run over characters of the same type
			auto addUnknown = [&](uint32_t end) {
				if(found) stbds_header(found)->length = 0;
				JapaneseDict_Unknown(&s_dict, c.defaultType, &found);
				add(end, true);
			};
			uint32_t groupEnd = 0;
			if(c.group) {
				groupEnd = at + 1;
				while(groupEnd < n && (cls[groupEnd - 1].types & cls[groupEnd].types) != 0) groupEnd++;
				if(groupEnd - at <= kMaxUnknownGroup + 1) addUnknown(groupEnd);
			}
			uint32_t end = at + 1;
			for(uint32_t len = 1; len <= c.length && end <= n; len++) {
				if(end != groupEnd) addUnknown(end);
				if(end >= n || (c.types & cls[end].types) == 0) break;
				end++;
			}
			if(!any) addUnknown(at + 1);
		}

		int32_t total;
		arrfree(found);

		int32_t last = cheapestPrev(n, JapaneseDict_BoundaryRow(&s_dict), total);
		char*	pronBuf = NULL;
		for(; last > 0; last = nodes[last].prev) {
			const Node&  node = nodes[last];
			JapaneseWord w;
			w.begin	  = offset[node.begin];
			w.len	  = offset[node.end] - w.begin;
			w.pos	  = JapaneseDict_PosId(&s_dict, node.entry.context);
			w.form	  = JapaneseDict_ConjugationForm(&s_dict, node.entry.context);
			w.rule	  = JapaneseDict_ChainRule(&s_dict, node.entry.chain);
			w.accent  = node.entry.accent;
			w.unknown = node.unknown;

			// a compound is one word per accent unit, the list is reversed below
			JapaneseDict_Pronunciation(&s_dict, &node.entry, &pronBuf);
			std::string pron(pronBuf, arrlenu(pronBuf));
			size_t	    first = words.size();
			for(size_t at = 0;;) {
				size_t end = pron.find('\xFF', at);
				std::string unit = pron.substr(at, end == std::string::npos ? end : end - at);
				w.pron.assign(unit.size() * 3, '\0');
				w.pron.resize(JapaneseDict_PronToHiragana(unit.data(), unit.size(), &w.pron[0]));
				words.insert(words.begin() + first, w);
				if(end == std::string::npos) break;
				w.accent       = (uint8_t)pron[end + 1];
				w.compoundUnit = true;
				at	       = end + 2;
			}
		}
		arrfree(pronBuf);
		std::reverse(words.begin(), words.end());
		return words;
	}

} // namespace KonTalk
