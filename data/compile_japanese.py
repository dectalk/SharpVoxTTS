# Builds assets/japanese/words.dict from a compiled Open JTalk NAIST-jdic directory.
# usage: compile_japanese.py <open_jtalk_dic_utf_8 dir> <output>
import re
import struct
import sys
from collections import Counter
from pathlib import Path

MAGIC = b"NJDC"
VERSION = 3
BLOCK_SIZE = 32
LEADS = 28  # first bytes of two byte characters
FIELDS_ONE = 190  # field sets with a one byte code, then first bytes of two byte codes
FIELDS_LEADS = 65
ESCAPE = 255


def to_kana(text, accents):
    # katakana to one byte each, offset from U+30A0, 0 marks a devoiced mora
    # 255 separates the accent units of a compound, followed by the accent of the next unit
    out = bytearray()
    unit = 0
    for c in text:
        if c == "\u2019":
            out.append(0)
            continue
        if c == ":":
            unit += 1
            out += bytes([255, accents[unit]])
            continue
        o = ord(c)
        if 0x3041 <= o <= 0x3096:
            o += 0x60
        if not 0x30A1 <= o <= 0x30FF:
            return None
        out.append(o - 0x30A0)
    return bytes(out)


class MecabDict:
    def __init__(self, path):
        d = Path(path).read_bytes()
        head = struct.unpack("<10I", d[:40])
        dsize, tsize, fsize = head[6], head[7], head[8]
        self.units = struct.unpack(f"<{dsize // 4}i", d[72:72 + dsize])
        self.tok = d[72 + dsize:72 + dsize + tsize]
        self.feat = d[72 + dsize + tsize:72 + dsize + tsize + fsize]

    def keys(self):
        # depth first walk of the double array
        base = self.units[0::2]
        check = self.units[1::2]
        n = len(base)
        children = {}
        for i in range(n):
            if base[i] != 0 and check[i] >= 0:
                children.setdefault(check[i], []).append(i)
        stack = [(base[0], b"")]
        while stack:
            b, key = stack.pop()
            for i in children.get(b, ()):
                c = i - b - 1
                if c == -1:
                    if base[i] < 0:
                        yield key, -base[i] - 1
                elif 0 <= c < 256 and base[i] > 0:
                    stack.append((base[i], key + bytes([c])))

    def tokens(self, value):
        for k in range(value & 255):
            o = ((value >> 8) + k) * 16
            lc, rc, pos, cost, feat = struct.unpack("<HHHhI", self.tok[o:o + 12])
            f = self.feat[feat:self.feat.index(b"\0", feat)].decode("utf-8").split(",")
            yield lc, rc, pos, cost, f


def accents_of(f):
    # one accent per unit, 255 for none
    out = []
    for unit in (f[9] if len(f) > 9 else "*").split(":"):
        m = re.match(r"(\d+)/", unit)
        out.append(min(int(m.group(1)), 255) if m else 255)
    return out


def kana_offset(c):
    if "\u3041" <= c <= "\u3096":
        return ord(c) - 0x3040
    return ord(c) - 0x30A0 if "\u30a1" <= c <= "\u30ff" else None


def char_codes(words):
    # one byte for kana and the commonest others, two for the rest
    counts = Counter(c for k, _ in words for c in k)
    kana = sorted(c for c in counts if "\u3041" <= c <= "\u30ff")
    others = sorted((c for c in counts if c not in kana), key=lambda c: (-counts[c], c))
    singles = 256 - LEADS - len(kana)
    common, rest = sorted(others[:singles]), sorted(others[singles:])
    assert len(rest) <= LEADS * 256
    codes = {c: bytes([i]) for i, c in enumerate(kana + common)}
    for i, c in enumerate(rest):
        codes[c] = bytes([256 - LEADS + (i >> 8), i & 255])
    return kana, common, rest, codes


def field_codes(words):
    sets = Counter(fs for _, _, recs in words for fs, _ in recs)
    kinds = [k for k, _ in Counter(fs[:3] for _, _, recs in words for fs, _ in recs).most_common()]
    kind_ids = {k: i for i, k in enumerate(kinds)}
    table = [s for s, _ in sets.most_common(FIELDS_ONE + FIELDS_LEADS * 256)]
    ids = {s: i for i, s in enumerate(table)}

    def code(s):
        i = ids.get(s)
        if i is None:
            return bytes([ESCAPE]) + struct.pack("<Hh", kind_ids[s[:3]], s[3])
        if i < FIELDS_ONE:
            return bytes([i])
        i -= FIELDS_ONE
        return bytes([FIELDS_ONE + (i >> 8), i & 255])

    return kinds, [(kind_ids[s[:3]], s[3]) for s in table], code


def front_code(words):
    # spellings share a prefix with the previous word, pronunciations with the previous record
    # kana ending the spelling is left out of the pronunciation, gap counts the kana that differs
    rows, prev, prev_pron = [], b"", b""
    for n, (key, text, recs) in enumerate(words):
        lcp = 0
        if n % BLOCK_SIZE == 0:
            prev_pron = b""
        else:
            lcp = common_prefix(key, prev)
        prev = key
        run = 0
        while run < len(text) and kana_offset(text[-1 - run]) is not None:
            run += 1
        out = []
        for r, (fs, pron) in enumerate(recs):
            same = 0
            while same < min(run, len(pron)) and kana_offset(text[-1 - same]) == pron[-1 - same]:
                same += 1
            body = pron[:len(pron) - same]
            pron_lcp = common_prefix(body, prev_pron)
            out.append((int(r == len(recs) - 1), run - same, pron_lcp, body[pron_lcp:], fs))
            prev_pron = pron
        rows.append((lcp, key[lcp:], out))
    return rows


def common_prefix(a, b):
    n = 0
    while n < min(len(a), len(b)) and a[n] == b[n]:
        n += 1
    return n


def pron_segments(rows):
    # single kana plus the most frequent pairs, merged until every byte value is used
    counts = Counter(pron for _, _, recs in rows for _, _, _, pron, _ in recs)
    seqs = [([bytes([x]) for x in p], n) for p, n in sorted(counts.items()) if p]
    segments = sorted(set(x for s, _ in seqs for x in s))
    while len(segments) < 256:
        pairs = Counter()
        for s, n in seqs:
            for pair in zip(s, s[1:]):
                pairs[pair] += n
        x, y = max(pairs, key=lambda p: (pairs[p], p))
        segments.append(x + y)
        for k, (s, n) in enumerate(seqs):
            out, i = [], 0
            while i < len(s):
                if s[i:i + 2] == [x, y]:
                    out.append(x + y)
                    i += 2
                else:
                    out.append(s[i])
                    i += 1
            seqs[k] = (out, n)
    ids = {s: i for i, s in enumerate(segments)}
    longest = max(map(len, segments))
    memo = {}

    def encode(p):
        # fewest segments
        if p not in memo:
            best = [(0, b"")]
            for i in range(1, len(p) + 1):
                best.append(min((best[i - n][0] + 1, best[i - n][1] + bytes([ids[p[i - n:i]]]))
                                for n in range(1, min(longest, i) + 1) if p[i - n:i] in ids))
            memo[p] = best[-1][1]
        return memo[p]

    return segments, encode


def pack_matrix(m, lsize, contexts):
    # rows are left ids, unused and duplicate rows and columns are dropped, cells index a value table in 14 bits
    lefts = sorted({0} | {c[0] for c in contexts})
    rights = sorted({0} | {c[1] for c in contexts})
    cols, rows = {}, {}
    right = {r: cols.setdefault(tuple(m[r + lsize * l] for l in lefts), len(cols)) for r in rights}
    keep = {}
    for r in rights:
        keep.setdefault(right[r], r)
    left = {l: rows.setdefault(tuple(m[r + lsize * l] for r in keep.values()), len(rows)) for l in lefts}
    values = sorted({v for row in rows for v in row})
    assert len(values) <= 1 << 14
    ids = {v: i for i, v in enumerate(values)}
    cells = bytearray()
    for row in rows:
        acc = n = 0
        for v in row:
            acc |= ids[v] << n
            n += 14
            while n >= 8:
                cells.append(acc & 255)
                acc >>= 8
                n -= 8
        # rows start on a byte
        if n:
            cells.append(acc)
    return values, left, right, bytes(cells) + bytes(2)


def main():
    src = Path(sys.argv[1])
    sysd = MecabDict(src / "sys.dic")
    unkd = MecabDict(src / "unk.dic")
    contexts, chains, types, forms = {}, {"*": 0}, {}, {}

    def context(lc, rc, pos, f):
        ctype = types.setdefault(f[4], len(types))
        cform = forms.setdefault(f[5], len(forms))
        return contexts.setdefault((lc, rc, pos, ctype, cform), len(contexts))

    def fields(lc, rc, pos, cost, f):
        chain = chains.setdefault(f[10] if len(f) > 10 else "*", len(chains))
        return context(lc, rc, pos, f), accents_of(f)[0], chain, cost

    def record(lc, rc, pos, cost, f):
        accents = accents_of(f)
        pron = to_kana(f[8], accents) if len(f) > 8 else b""
        if pron is None:
            pron = to_kana(f[7], accents) or b""
        return fields(lc, rc, pos, cost, f), pron

    words = []
    for key, value in sysd.keys():
        # identical readings of one context are one candidate
        words.append((key.decode("utf-8"), list(dict.fromkeys(record(*t) for t in sysd.tokens(value)))))
    words.sort()
    kana, common, rest, codes = char_codes(words)
    words = sorted((b"".join(codes[c] for c in k), k, recs) for k, recs in words)
    kinds, field_sets, field_code = field_codes(words)
    rows = front_code(words)
    segments, encode = pron_segments(rows)
    word_shapes = [s for s, _ in Counter((lcp, len(tail)) for lcp, tail, _ in rows).most_common(ESCAPE)]
    record_shapes = [s for s, _ in Counter(
        (last, gap, lcp, len(encode(pron))) for _, _, recs in rows for last, gap, lcp, pron, _ in recs
    ).most_common(ESCAPE)]

    def shape_code(table):
        ids = {s: i for i, s in enumerate(table)}
        return lambda s: bytes([ids[s]]) if s in ids else bytes([ESCAPE, *s])

    word_code, record_code = shape_code(word_shapes), shape_code(record_shapes)
    blob, index = bytearray(), []
    for n, (lcp, tail, recs) in enumerate(rows):
        if n % BLOCK_SIZE == 0:
            index.append(len(blob))
        blob += word_code((lcp, len(tail))) + tail
        for last, gap, pron_lcp, pron, fs in recs:
            code = encode(pron)
            blob += record_code((last, gap, pron_lcp, len(code))) + field_code(fs) + code

    cd = (src / "char.bin").read_bytes()
    ncat = struct.unpack("<I", cd[:4])[0]
    names = [cd[4 + 32 * i:36 + 32 * i].split(b"\0")[0].decode() for i in range(ncat)]
    vals = struct.unpack("<65535I", cd[4 + 32 * ncat:4 + 32 * ncat + 4 * 65535])
    runs = []
    for cp, v in enumerate(vals):
        if not runs or runs[-1][1] != v:
            runs.append((cp, v))

    unk = dict((k.decode(), v) for k, v in unkd.keys())
    unknown = bytearray()
    for name in names:
        recs = [fields(*t) for t in unkd.tokens(unk[name])] if name in unk else []
        unknown += bytes([len(recs)]) + b"".join(struct.pack("<HhBB", c, cost, a, h) for c, a, h, cost in recs)

    matrix = (src / "matrix.bin").read_bytes()
    lsize, rsize = struct.unpack("<HH", matrix[:4])
    values, left, right, cells = pack_matrix(struct.unpack_from(f"<{lsize * rsize}h", matrix, 4), lsize, contexts)

    def names(table):
        return b"".join(c.encode() + b"\0" for c in table)

    sections = [
        b"".join(o.to_bytes(3, "little") for o in index),
        bytes(blob),
        b"".join(struct.pack("<HHHBBHH", *c, left[c[0]], right[c[1]]) for c in contexts),
        b"".join(struct.pack("<II", cp, v) for cp, v in runs),
        bytes(unknown),
        struct.pack(f"<{len(values)}h", *values),
        cells,
        b"".join(c.to_bytes(3, "little") for group in (kana, common, rest) for c in map(ord, group)),
        b"".join(struct.pack("<HBB", *k) for k in kinds),
        b"".join(struct.pack("<Hh", k, cost) for k, cost in field_sets),
        bytes(x for s in word_shapes for x in s),
        bytes(x for s in record_shapes for x in s),
        b"".join(bytes([len(s)]) + s for s in segments),
        names(chains),
        names(types),
        names(forms),
    ]
    counts = [len(words), BLOCK_SIZE, len(index), len(contexts), len(runs), ncat, max(right.values()) + 1,
              len(kana), len(common), len(rest), FIELDS_ONE, left[0], right[0]]
    head = MAGIC + struct.pack("<I", VERSION) + struct.pack(f"<{len(counts)}I", *counts)
    offset = len(head) + 4 * len(sections)
    offsets, body = [], bytearray()
    for s in sections:
        pad = -(offset + len(body)) % 4
        body += bytes(pad)
        offsets.append(offset + len(body))
        body += s
    data = head + struct.pack(f"<{len(offsets)}I", *offsets) + bytes(body)

    Path(sys.argv[2]).write_bytes(data)
    print(f"{len(words)} surfaces, {sum(len(r) for _, _, r in words)} tokens, {len(contexts)} contexts, {len(data)} bytes")


main()
