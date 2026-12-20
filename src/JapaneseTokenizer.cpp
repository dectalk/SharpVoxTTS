#include "../include/JapaneseTokenizer.hpp"
#include <algorithm>
#include <climits>
#include "../include/AssetArchive.h"
#include "../include/JapaneseDict.hpp"
#include "../include/JapaneseParser.hpp"

namespace KonTalk {

	static JapaneseDict s_dict;

	static const uint32_t kMaxUnknownGroup = 24;

	bool JapaneseTokenizer::Init() {
		Asset dict = Asset_Find("japanese.dict");
		return dict.data != nullptr && s_dict.Load(dict.data, dict.size);
	}

	void JapaneseTokenizer::Shutdown() {
		s_dict = JapaneseDict();
	}

	bool JapaneseTokenizer::IsAvailable() {
		return s_dict.IsLoaded();
	}

	namespace {
		struct Node {
			JapaneseDict::Entry entry;
			uint32_t	    begin; // character positions
			uint32_t	    end;
			int32_t		    total;
			int32_t		    prev;
			bool		    unknown;
		};
	} // namespace

	std::vector<JapaneseWord> JapaneseTokenizer::Tokenize(const std::string& text) {
		std::vector<JapaneseWord> words;
		if(!s_dict.IsLoaded() || text.empty()) {
			return words;
		}

		const uint8_t*	      bytes = reinterpret_cast<const uint8_t*>(text.data());
		std::vector<uint32_t> offset, keyOffset;
		std::vector<bool>     known;
		std::string	      key; // the text in dictionary character codes
		std::vector<JapaneseDict::CharClass> cls;
		for(size_t i = 0; i < text.size();) {
			offset.push_back((uint32_t)i);
			uint32_t cp = JapaneseParser::Utf8Decode(bytes, text.size(), i);
			cls.push_back(s_dict.Classify(cp));
			keyOffset.push_back((uint32_t)key.size());
			known.push_back(s_dict.EncodeChar(cp, key));
		}
		const uint32_t n = (uint32_t)offset.size();
		offset.push_back((uint32_t)text.size());
		keyOffset.push_back((uint32_t)key.size());
		const uint8_t* keyBytes = reinterpret_cast<const uint8_t*>(key.data());

		std::vector<Node>		   nodes;
		std::vector<std::vector<int32_t>> ending(n + 1);
		Node bos;
		bos.begin = bos.end = 0;
		bos.total	    = 0;
		bos.prev	    = -1;
		bos.unknown	    = false;
		nodes.push_back(bos);
		ending[0].push_back(0);

		auto columnOf = [&](int32_t node) -> uint16_t {
			return node == 0 ? s_dict.BoundaryColumn() : s_dict.Column(nodes[node].entry.context);
		};
		auto cheapestPrev = [&](uint32_t at, uint16_t row, int32_t& total) -> int32_t {
			int32_t best = -1;
			total	     = INT_MAX;
			for(size_t k = ending[at].size(); k-- > 0;) {
				int32_t p = ending[at][k];
				int32_t c = nodes[p].total + s_dict.Connection(columnOf(p), row);
				if(c < total) {
					total = c;
					best  = p;
				}
			}
			return best;
		};

		std::vector<JapaneseDict::Entry> found;
		for(uint32_t at = 0; at < n; at++) {
			if(ending[at].empty()) continue;
			bool any = false;

			auto add = [&](uint32_t end, bool unknown) {
				// cheapestPrev walks backwards, so the first listed reading wins a tie
				for(size_t k = found.size(); k-- > 0;) {
					const auto& e = found[k];
					Node node;
					node.entry   = e;
					node.begin   = at;
					node.end     = end;
					node.unknown = unknown;
					node.prev    = cheapestPrev(at, s_dict.Row(e.context), node.total);
					node.total += e.cost;
					ending[end].push_back((int32_t)nodes.size());
					nodes.push_back(node);
					any = true;
				}
			};

			for(uint32_t end = at + 1; end <= n && known[end - 1]; end++) {
				found.clear();
				bool more = s_dict.Find(keyBytes + keyOffset[at], keyOffset[end] - keyOffset[at], found);
				add(end, false);
				if(!more) break;
			}

			const JapaneseDict::CharClass& c = cls[at];
			if(any && !c.invoke) continue;

			// unknown words run over characters of the same type
			auto addUnknown = [&](uint32_t end) {
				found.clear();
				s_dict.Unknown(c.defaultType, found);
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
		int32_t last = cheapestPrev(n, s_dict.BoundaryRow(), total);
		for(; last > 0; last = nodes[last].prev) {
			const Node&  node = nodes[last];
			JapaneseWord w;
			w.begin	  = offset[node.begin];
			w.len	  = offset[node.end] - w.begin;
			w.pos	  = s_dict.PosId(node.entry.context);
			w.form	  = s_dict.ConjugationForm(node.entry.context);
			w.rule	  = s_dict.ChainRule(node.entry.chain);
			w.accent  = node.entry.accent;
			w.unknown = node.unknown;

			// a compound is one word per accent unit, the list is reversed below
			std::string pron  = s_dict.Pronunciation(node.entry);
			size_t	    first = words.size();
			for(size_t at = 0;;) {
				size_t end = pron.find('\xFF', at);
				w.pron	   = JapaneseDict::PronToHiragana(pron.substr(at, end == std::string::npos ? end : end - at));
				words.insert(words.begin() + first, w);
				if(end == std::string::npos) break;
				w.accent       = (uint8_t)pron[end + 1];
				w.compoundUnit = true;
				at	       = end + 2;
			}
		}
		std::reverse(words.begin(), words.end());
		return words;
	}

} // namespace KonTalk
