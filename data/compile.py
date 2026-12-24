import heapq
import re
import struct
from collections import Counter

MAGIC = b"STDK"
VERSION = 2
HEADER_SIZE = 32
BLOCK_SIZE = 16
MAX_CODE_LEN = 24
MAX_KEY = 32
MAX_PRON = 32
MAX_PRON_LCP = 15
END = 255

# Code contexts: three single ones, then letters and phonemes by predecessor
CTX_SUFFIX = 0
CTX_KEY_LCP = 1
CTX_PRON_LCP = 2
CTX_LETTER = 3
CTX_PHONEME = CTX_LETTER + 27
CTX_COUNT = CTX_PHONEME + 57

# Suffix pairs that save the most bits on this dictionary, letters then phonemes
SUFFIXES = [
    ("S", "Z"), ("N", "AX N"), ("ING", "IX NG"), ("ER", "ER"), ("D", "D"),
    ("S", "S"), ("E", ""), ("T", "T"), ("A", "AX"), ("Y", "IY"), ("L", "L"),
    ("O", "OW"), ("N", "N"), ("I", "IY"), ("K", "K"), ("LE", "AX L"),
    ("ATION", "EY1 SH AX N"), ("M", "M"), ("IC", "IX K"), ("MAN", "M AX N"),
    ("L", "AX L"), ("TE", "T"), ("LY", "L IY"), ("SKI", "S K IY"),
    ("RG", "B ER G"), ("ED", "D"), ("NE", "N"), ("R", "R"), ("H", ""),
    ("ED", "T"), ("MENT", "M AX N T"),
]

PHONEME_NAMES = {
    0: "IY", 1: "IH", 2: "EH", 3: "AE", 4: "IX", 5: "AX", 6: "ER", 7: "AH",
    8: "AA", 9: "AO", 10: "UH", 11: "UW", 12: "EY", 13: "AY", 14: "OY",
    15: "AW", 16: "OW", 17: "YU", 18: "IR", 19: "XR", 20: "AR", 21: "OR",
    22: "UR", 23: "SIL", 24: "M", 25: "N", 26: "NG", 27: "W", 28: "Y",
    29: "R", 30: "L", 31: "RX", 32: "LX", 33: "EL", 34: "EN", 35: "F",
    36: "V", 37: "TH", 38: "DH", 39: "S", 40: "Z", 41: "SH", 42: "ZH",
    43: "HH", 44: "P", 45: "B", 46: "T", 47: "D", 48: "K", 49: "G",
    50: "CH", 51: "JH", 52: "TX", 53: "DX", 54: "QX", 55: "DD",
}
NAME_TO_ID = {name: pid for pid, name in PHONEME_NAMES.items()}

VOWEL_IDS = set(range(0, 23))
STRESS_PRIMARY = 56
STRESS_SECONDARY = 57


def phons_to_tokens(phons):
    tokens = []
    pending = ""
    for b in phons:
        if b == STRESS_PRIMARY:
            pending = "1"
            continue
        if b == STRESS_SECONDARY:
            pending = "2"
            continue
        name = PHONEME_NAMES.get(b)
        if name is None:
            raise ValueError("unknown phoneme byte %d" % b)
        if pending:
            if b not in VOWEL_IDS:
                raise ValueError("stress marker before non-vowel %s" % name)
            name += pending
            pending = ""
        tokens.append(name)
    if pending:
        raise ValueError("trailing stress marker with no vowel")
    return tokens


def tokens_to_phons(tokens):
    phons = []
    for tok in tokens:
        base, stress = tok, ""
        if tok and tok[-1] in "012" and tok[:-1] in NAME_TO_ID:
            base, stress = tok[:-1], tok[-1]
        pid = NAME_TO_ID.get(base)
        if pid is None:
            raise ValueError("unknown phoneme token %r" % tok)
        if stress in ("1", "2"):
            if pid not in VOWEL_IDS:
                raise ValueError("stress on non-vowel token %r" % tok)
            phons.append(STRESS_PRIMARY if stress == "1" else STRESS_SECONDARY)
        phons.append(pid)
    return phons


def merge_stress(phons):
    merged = []
    stress = 0
    for b in phons:
        if b == STRESS_PRIMARY:
            stress = 64
        elif b == STRESS_SECONDARY:
            stress = 128
        else:
            merged.append(b + stress)
            stress = 0
    return merged


def common_prefix(a, b):
    n = 0
    while n < len(a) and n < len(b) and a[n] == b[n]:
        n += 1
    return n


def choose_suffix(word, pron, key_lcp, pron_lcp, suffixes):
    best, best_gain = 0, 0
    for i, (letters, phons) in enumerate(suffixes):
        stem, root = len(word) - len(letters), len(pron) - len(phons)
        if stem < 0 or root < 0 or word[stem:] != letters or pron[root:] != phons:
            continue
        # Weights approximate the cost of a letter and a phoneme in tenths of a bit
        gain = 34 * (len(word) - max(key_lcp, stem)) + 40 * (len(pron) - max(pron_lcp, root))
        if gain > best_gain:
            best, best_gain = i + 1, gain
    return best


def block_symbols(block, suffixes):
    symbols = []
    prev_word, prev_pron = b"", []
    for i, (word, pron) in enumerate(block):
        code = choose_suffix(word, pron, common_prefix(prev_word, word),
                             min(MAX_PRON_LCP, common_prefix(prev_pron, pron)), suffixes)
        letters, phons = suffixes[code - 1] if code else (b"", [])
        stem, root = word[:len(word) - len(letters)], pron[:len(pron) - len(phons)]
        symbols.append((CTX_SUFFIX, code))

        lcp = 0
        if i > 0:
            lcp = common_prefix(prev_word, stem)
            symbols.append((CTX_KEY_LCP, lcp))
        last = stem[lcp - 1] - 64 if lcp else 0
        for c in stem[lcp:]:
            symbols.append((CTX_LETTER + last, c))
            last = c - 64
        symbols.append((CTX_LETTER + last, END))

        lcp = 0
        if i > 0:
            lcp = min(MAX_PRON_LCP, common_prefix(prev_pron, root))
            symbols.append((CTX_PRON_LCP, lcp))
        last = (root[lcp - 1] & 63) + 1 if lcp else 0
        for b in root[lcp:]:
            symbols.append((CTX_PHONEME + last, b))
            last = (b & 63) + 1
        symbols.append((CTX_PHONEME + last, END))
        prev_word, prev_pron = word, pron
    return symbols


# Huffman (1952), Proc. IRE 40(9), ties broken by creation order
def code_lengths(counts):
    if len(counts) == 1:
        return {sym: 1 for sym in counts}
    lengths = dict.fromkeys(counts, 0)
    heap = [(n, i, [sym]) for i, (sym, n) in enumerate(sorted(counts.items()))]
    heapq.heapify(heap)
    serial = len(heap)
    while len(heap) > 1:
        n1, _, s1 = heapq.heappop(heap)
        n2, _, s2 = heapq.heappop(heap)
        for sym in s1 + s2:
            lengths[sym] += 1
        heapq.heappush(heap, (n1 + n2, serial, s1 + s2))
        serial += 1
    return lengths


def canonical_codes(lengths):
    codes = {}
    code, prev = 0, 0
    for length, sym in sorted((n, s) for s, n in lengths.items()):
        code <<= length - prev
        codes[sym] = (code, length)
        code += 1
        prev = length
    return codes


def build_blob(entries):
    ordered = sorted((w.encode("ascii"), merge_stress(p)) for w, p in entries)
    suffixes = [(s.encode("ascii"), merge_stress(tokens_to_phons(p.split()))) for s, p in SUFFIXES]
    blocks = [block_symbols(ordered[i:i + BLOCK_SIZE], suffixes)
              for i in range(0, len(ordered), BLOCK_SIZE)]

    counts = [Counter() for _ in range(CTX_COUNT)]
    for symbols in blocks:
        for ctx, sym in symbols:
            counts[ctx][sym] += 1
    lengths = [code_lengths(c) if c else {} for c in counts]
    max_len = max(n for c in lengths for n in c.values())
    if max_len > MAX_CODE_LEN:
        raise ValueError("code length %d is over %d" % (max_len, MAX_CODE_LEN))
    codes = [canonical_codes(c) for c in lengths]

    suffix_table = bytearray([len(suffixes)])
    for letters, phons in suffixes:
        suffix_table += bytes([len(letters)]) + letters + bytes([len(phons)]) + bytes(phons)

    # Offset 0 marks a context that no symbol uses
    code_offsets, code_data = bytearray(), bytearray()
    for c in lengths:
        if not c:
            code_offsets += struct.pack("<H", 0)
            continue
        code_offsets += struct.pack("<H", CTX_COUNT * 2 + len(code_data))
        per_len = Counter(c.values())
        code_data += bytes(per_len[n] for n in range(1, max_len + 1))
        code_data += bytes(sym for _, sym in sorted((n, s) for s, n in c.items()))

    pointers, payload = bytearray(), bytearray()
    for symbols in blocks:
        pointers += struct.pack("<I", len(payload))[:3]
        if len(payload) >> 24:
            raise ValueError("payload too large for 24-bit pointers")
        bits, nbits = 0, 0
        for ctx, sym in symbols:
            code, length = codes[ctx][sym]
            bits = (bits << length) | code
            nbits += length
        pad = -nbits % 8
        payload += (bits << pad).to_bytes((nbits + pad) // 8, "big")

    suffix_off = HEADER_SIZE
    code_off = suffix_off + len(suffix_table)
    pointer_off = code_off + len(code_offsets) + len(code_data)
    payload_off = pointer_off + len(pointers)
    header = MAGIC + struct.pack("<HBBIIIIII", VERSION, BLOCK_SIZE, max_len, len(ordered),
                                 payload_off + len(payload), suffix_off, code_off,
                                 pointer_off, payload_off)
    return bytes(header + suffix_table + code_offsets + code_data + pointers + payload)


# Decodes serialized bytes only and shares no state with build_blob
def parse_blob(blob):
    if blob[:4] != MAGIC:
        raise ValueError("bad STDICT magic")
    (version, block_size, max_len, count, total, suffix_off, code_off,
     pointer_off, payload_off) = struct.unpack_from("<HBBIIIIII", blob, 4)
    if version != VERSION or total != len(blob):
        raise ValueError("bad STDICT version or size")

    suffixes = [(b"", b"")]
    pos = suffix_off + 1
    for _ in range(blob[suffix_off]):
        n = blob[pos]
        letters = blob[pos + 1:pos + 1 + n]
        pos += 1 + n
        n = blob[pos]
        suffixes.append((letters, blob[pos + 1:pos + 1 + n]))
        pos += 1 + n
    if pos != code_off:
        raise ValueError("bad suffix table")

    tables = []
    for ctx in range(CTX_COUNT):
        rel = struct.unpack_from("<H", blob, code_off + ctx * 2)[0]
        table = {}
        if rel:
            pos = code_off + rel + max_len
            code = 0
            for length in range(1, max_len + 1):
                code <<= 1
                for _ in range(blob[code_off + rel + length - 1]):
                    table[(length, code)] = blob[pos]
                    code += 1
                    pos += 1
        tables.append(table)

    entries = []
    bitpos = 0

    def read(ctx):
        nonlocal bitpos
        code, length = 0, 0
        while length < max_len:
            code = (code << 1) | ((blob[bitpos >> 3] >> (7 - (bitpos & 7))) & 1)
            bitpos += 1
            length += 1
            if (length, code) in tables[ctx]:
                return tables[ctx][(length, code)]
        raise ValueError("invalid code in context %d" % ctx)

    for i in range(count):
        first = i % block_size == 0
        if first:
            ptr = pointer_off + i // block_size * 3
            bitpos = (payload_off + int.from_bytes(blob[ptr:ptr + 3], "little")) * 8
            word, pron = b"", b""
        letters, phons = suffixes[read(CTX_SUFFIX)]
        word = word[:0 if first else read(CTX_KEY_LCP)]
        while True:
            c = read(CTX_LETTER + (word[-1] - 64 if word else 0))
            if c == END:
                break
            word += bytes([c])
        word += letters
        pron = pron[:0 if first else read(CTX_PRON_LCP)]
        while True:
            b = read(CTX_PHONEME + ((pron[-1] & 63) + 1 if pron else 0))
            if b == END:
                break
            pron += bytes([b])
        pron += phons
        out = []
        for b in pron:
            if b >> 6:
                out.append(STRESS_PRIMARY if b >> 6 == 1 else STRESS_SECONDARY)
            out.append(b & 63)
        entries.append((word.decode("ascii"), out))
    return entries


def load_source(path):
    entries = []
    seen = set()
    with open(path, "r") as f:
        for lineno, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line or line.lstrip().startswith("#"):
                continue
            if "\t" in line:
                word, rest = line.split("\t", 1)
            else:
                parts = line.split(None, 1)
                word, rest = parts[0], (parts[1] if len(parts) > 1 else "")
            word = word.strip().upper()
            if not word:
                continue
            if word in seen:
                raise ValueError("line %d: duplicate word %r" % (lineno, word))
            seen.add(word)
            try:
                phons = tokens_to_phons(rest.split())
            except ValueError as e:
                raise ValueError("line %d (%s): %s" % (lineno, word, e))
            if not re.fullmatch("[A-Z]+", word):
                raise ValueError("line %d: key %r is not A-Z" % (lineno, word))
            merged = len(merge_stress(phons))
            if len(word) > MAX_KEY or not 0 < merged <= MAX_PRON:
                raise ValueError("line %d: bad key or pronunciation length: %r" % (lineno, word))
            entries.append((word, phons))
    return entries


entries = load_source("english/words.dict")
blob = build_blob(entries)

# Nothing is written unless the blob decodes back to the source exactly
if parse_blob(blob) != sorted(entries):
    raise ValueError("blob does not decode to the source dictionary")

with open("assets/english/words.dict", "wb") as f:
    f.write(blob)

print("compiled %d entries into a %d byte blob" % (len(entries), len(blob)))
