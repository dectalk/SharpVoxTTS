# Usage: compile_delta.py rules.delta out.delta (packs readable rules into the bytecode src/Delta.c runs)
import re
import struct
import sys
from collections import Counter

MAGIC = b"DLTA"
VERSION = 1
HEADER_SIZE = 20
MAX_FEATURES = 32

# Pattern codes, anything lower is an index into the element table
EXTENDED = 239  # next byte adds to it, for programs with many elements
CAPTURE, POSITION, SPLIT, JUMP, TARGET_END = 240, 241, 242, 243, 244
NO_ELEMENT = 255
MATCH_NAME, MATCH_VALUE, MATCH_FEATURES, MATCH_EDGE = range(4)
AT_POINTER, AT_LEFT, AT_RIGHT = range(3)
TEST_PATTERN, TEST_AND, TEST_OR, TEST_NOT, TEST_ALWAYS = range(5)
IF, FORALL, INSERT, DELETE, MARK, CONVERT, REWRITE = range(7)

# Code lengths of a rule's left context, right side and output packed in one byte
MAX_LEFT, MAX_RIGHT, MAX_OUT = 6, 7, 6
LONG_RULE = MAX_LEFT * MAX_RIGHT * MAX_OUT

CHAR = r"[A-Za-z0-9_+\x80-\U0010ffff]"  # any accent or IPA sign can be part of a name
LEXER = re.compile(
    rf"(?P<space>[ \t\r\n]+|::[^\n]*)|%(?P<stream>{CHAR}+)|\^(?P<pointer>{CHAR}+)|'(?P<quoted>[^']*)'"
    rf"|(?P<number>[0-9]+(?:\.[0-9]+)*(?!{CHAR}))|(?P<id>{CHAR}+)|(?P<op>\.\.\.|->|\\\\|//|.)", re.S)


class DeltaError(Exception):
    pass


class Stream:
    def __init__(self, name):
        self.name = name
        self.numeric = False
        self.features = []
        self.fields = []  # bits that exclude each other, per bit
        self.entries = {}


class Compiler:
    def __init__(self, text, order=()):
        self.tokens = []
        line = 1
        for m in LEXER.finditer(text):
            if m.lastgroup != "space":
                kind = "id" if m.lastgroup == "quoted" else m.lastgroup
                self.tokens.append((kind, m[m.lastgroup], line))
            line += m[0].count("\n")
        self.tokens.append(("end", "", line))
        self.at = 0
        self.streams = []
        self.pointers = ["left", "right"]
        self.elements = {e: i for i, e in enumerate(order)}
        self.uses = Counter()

    # Reading

    def fail(self, what):
        kind, text, line = self.tokens[self.at]
        raise DeltaError(f"line {line}, {what} near '{text}'")

    def peek(self, *ops):
        kind, text, _ = self.tokens[self.at]
        return kind == "op" and text in ops

    def kind(self):
        return self.tokens[self.at][0]

    def take(self):
        self.at += 1
        return self.tokens[self.at - 1][1]

    def accept(self, op):
        if self.peek(op):
            self.at += 1
            return True
        return False

    def expect(self, op):
        if not self.accept(op):
            self.fail(f"expected '{op}'")

    def word(self, w):
        if self.tokens[self.at][:2] == ("id", w):
            self.at += 1
            return True
        return False

    def name(self):
        if self.kind() not in ("id", "number", "stream", "pointer"):
            self.fail("expected a name")
        return self.take()

    def open_until(self, w):
        if self.kind() == "end":
            self.fail(f"expected '{w}'")
        return not self.word(w)

    # Declarations

    # stream %name: field: value(member member), value; name: member; end %name;
    def parse_stream(self):
        if self.kind() != "stream":
            self.fail("expected a stream")
        st = Stream(self.take())
        self.expect(":")
        while self.open_until("end"):
            plain = self.word("name")  # members listed under name have no feature
            if not plain:
                self.name()
            self.expect(":")
            if plain and self.word("number"):
                st.numeric = True
            first = len(st.features)
            while not self.peek(";"):
                name = self.name()
                if plain:
                    st.entries.setdefault(name, 0)
                else:
                    if len(st.features) == MAX_FEATURES:
                        self.fail("too many features")
                    bit = 1 << len(st.features)
                    st.features.append(name)
                    if self.accept("("):
                        while not self.accept(")"):
                            member = self.name()
                            st.entries[member] = st.entries.get(member, 0) | bit
                            self.accept(",")
                self.accept(",")
            field = sum(1 << i for i in range(first, len(st.features)))
            st.fields += [field] * (len(st.features) - first)
            self.expect(";")
        if self.kind() == "stream":
            self.take()
        self.expect(";")
        self.streams.append(st)

    def stream(self):
        if self.kind() == "stream":
            for i, st in enumerate(self.streams):
                if st.name == self.tokens[self.at][1]:
                    self.at += 1
                    return i
        self.fail("expected a declared stream")

    def pointer(self):
        if self.kind() != "pointer":
            self.fail("expected a pointer")
        name = self.take()
        if name not in self.pointers:
            self.pointers.append(name)
        if len(self.pointers) > 64:
            self.fail("too many pointers")
        return self.pointers.index(name)

    # ^name, or the nearest mark of a stream left or right of it, \\%stream ^name and //%stream ^name
    def at_position(self):
        return self.kind() == "pointer" or self.peek("\\\\", "//")

    def position(self):
        where, stream = AT_POINTER, b""
        if self.peek("\\\\", "//"):
            where = AT_LEFT if self.take() == "\\\\" else AT_RIGHT
            stream = bytes([self.stream()])
        return bytes([where << 6 | self.pointer()]) + stream

    # Patterns, lists of tuples in reading order

    def features(self, stream):
        need = ban = 0
        while not self.accept(">"):
            no = self.accept("~")
            if self.tokens[self.at][1] not in self.streams[stream].features:
                self.fail("unknown feature")
            bit = 1 << self.streams[stream].features.index(self.take())
            need, ban = (need, ban | bit) if no else (need | bit, ban)
            self.accept(",")
        return need, ban

    def token(self, stream):
        st = self.streams[stream]
        if st.numeric:
            sign = -1.0 if self.accept("-") else 1.0
            if self.kind() != "number":
                self.fail("expected a number")
            return (MATCH_VALUE, stream, "", sign * float(self.take()), 0)
        if self.kind() not in ("id", "number") or self.tokens[self.at][1] not in st.entries:
            self.fail("name is not in the stream")
        name = self.take()
        return (MATCH_NAME, stream, name, st.entries[name], 0)

    def at_pattern_end(self):
        return self.kind() == "end" or self.peek("->", "]", "|", "}", ")", ";", "/")

    def pattern(self, stream):
        out = []
        while not self.at_pattern_end():
            if self.accept("["):
                out += self.pattern(self.stream())
                self.expect("]")
            elif self.peek("{", "("):
                optional = self.take() == "("
                branches = [self.pattern(stream)]
                while self.accept("|"):
                    branches.append(self.pattern(stream))
                self.expect(")" if optional else "}")
                out.append(("either", branches + [[]] if optional else branches))
            elif self.word("_"):
                out.append(("anchor", self.position() if self.at_position() else None))
            elif self.accept("!"):
                out.append(("code", bytes([CAPTURE, self.pointer()])))
            elif self.at_position():
                out.append(("position", self.position(), stream))
            elif self.accept("<"):
                need, ban = self.features(stream)
                out.append((MATCH_FEATURES, stream, "", need, ban))
            elif self.accept("#"):
                out.append((MATCH_EDGE, stream, "", 0, 0))
            else:
                out.append(self.token(stream))
        return out

    def split_at_anchor(self, pattern):
        at = [i for i, e in enumerate(pattern) if e[0] == "anchor"]
        if len(at) != 1:
            self.fail("pattern needs one '_'")
        return pattern[:at[0]], pattern[at[0]][1], pattern[at[0] + 1:]

    # Code

    def element(self, e):
        self.uses[e] += 1
        i = self.elements.setdefault(e, len(self.elements))
        if i >= EXTENDED + 256:
            self.fail("too many different elements")
        return bytes([i]) if i < EXTENDED else bytes([EXTENDED, i - EXTENDED])

    # Elements are stored nearest first, so left contexts run backwards
    def code(self, pattern, forward):
        out = b""
        for e in pattern if forward else reversed(pattern):
            if e[0] == "either":
                branches = [self.code(b, forward) for b in e[1]]
                tail = branches.pop()
                for b in reversed(branches):
                    if len(b) + 2 > 255 or len(tail) > 255:
                        self.fail("pattern is too long")
                    tail = bytes([SPLIT, len(b) + 2]) + b + bytes([JUMP, len(tail)]) + tail
                out += tail
            elif e[0] == "anchor":
                self.fail("misplaced '_'")
            elif e[0] == "code":
                out += e[1]
            elif e[0] == "position":
                out += bytes([POSITION, e[2]]) + e[1]
            else:
                out += self.element(e)
        return out

    def sized(self, code):
        if len(code) > 0xFFFF:
            self.fail("program is too long")
        return struct.pack("<H", len(code)) + code

    def tokens_out(self, stream):
        out = b""
        while not self.at_pattern_end():
            out += self.element(self.token(stream))
        return out

    # target -> tokens / left _ right; returns the element its target starts with and its code
    def rule(self, source, to, rewrite):
        target = self.pattern(source)
        self.expect("->")
        if not target and not rewrite:
            self.fail("rule has no target")
        # 0 is silence, except where it is a value
        silent = not self.streams[to].numeric and self.tokens[self.at][:2] == ("number", "0")
        if silent:
            self.take()
        out = b"" if silent else self.tokens_out(to)
        left, right = [], []
        if self.accept("/"):
            left, _, right = self.split_at_anchor(self.pattern(source))
        self.expect(";")
        first = None
        if not rewrite and target[0][0] in (MATCH_NAME, MATCH_VALUE, MATCH_FEATURES) and target[0][1] == source:
            first = target.pop(0)
        a = self.code(left, False)
        b = self.code(target, True)
        b += (bytes([TARGET_END]) if b else b"") + self.code(right, True)
        if len(a) < MAX_LEFT and len(b) < MAX_RIGHT and len(out) < MAX_OUT:
            head = bytes([(len(a) * MAX_RIGHT + len(b)) * MAX_OUT + len(out)])
        elif max(len(a), len(b), len(out)) < 256:
            head = bytes([LONG_RULE, len(a), len(b), len(out)])
        else:
            self.fail("rule is too long")
        return first, head + a + b + out

    # convert %from -> %to: rules end; neighbours that start with the same element share its test
    def convert(self):
        source = self.stream()
        self.expect("->")
        to = self.stream()
        self.expect(":")
        groups = []
        while self.open_until("end"):
            first, code = self.rule(source, to, False)
            if not groups or groups[-1][0] != first:
                groups.append((first, []))
            groups[-1][1].append(code)
        self.expect(";")
        body = b"".join((bytes([NO_ELEMENT]) if f is None else self.element(f)) + self.sized(b"".join(r)) for f, r in groups)
        return bytes([CONVERT, source, to]) + self.sized(body)

    def rewrite(self):
        stream = self.stream()
        self.expect(":")
        body = b""
        while self.open_until("end"):
            body += self.rule(stream, stream, True)[1]
        self.expect(";")
        return bytes([REWRITE, stream]) + self.sized(body)

    # Returns the code and, for a pattern anchored at a pointer, its stream and that pointer
    def factor(self):
        if self.accept("~"):
            return bytes([TEST_NOT]) + self.factor()[0], None
        if self.accept("("):
            test = self.test()
            self.expect(")")
            return test
        self.expect("[")
        stream = self.stream()
        left, anchor, right = self.split_at_anchor(self.pattern(stream))
        self.expect("]")
        if anchor is None:
            self.fail("test has no anchor")
        a, b = self.code(left, False), self.code(right, True)
        if max(len(a), len(b)) > 255:
            self.fail("pattern is too long")
        walk = (stream, anchor[0]) if anchor[0] >> 6 == AT_POINTER else None
        return bytes([TEST_PATTERN]) + anchor + bytes([len(a), len(b)]) + a + b, walk

    def test(self):
        code, walk = self.factor()
        while self.peek("&", "|"):
            both = self.take() == "&"
            code = bytes([TEST_AND if both else TEST_OR]) + code + self.factor()[0]
            walk = walk if both else None
        return code, walk

    # ^a...^b, or one side only
    def range(self):
        a = b"" if self.peek("...") else self.position()
        self.expect("...")
        b = b"" if self.peek(";", "<") else self.position()
        if not a and not b:
            self.fail("range has no pointer")
        return bytes([(1 if a else 0) | (2 if b else 0)]) + a + b

    def statement(self):
        if self.kind() == "end":
            self.fail("expected a statement")
        if self.word("do"):
            out = b""
            while self.open_until("od"):
                out += self.statement()
            self.expect(";")
            return out
        if self.word("if"):
            cases = b""
            while self.open_until("fi"):
                cases += self.case(bytes([TEST_ALWAYS]) if self.word("else") else self.test()[0])
            self.expect(";")
            return bytes([IF]) + self.sized(cases)
        if self.word("forall"):
            test, walk = self.test()
            if walk is None:
                self.fail("forall needs a test anchored at a pointer")
            return bytes([FORALL, *walk]) + self.sized(self.case(test))
        if self.word("convert"):
            return self.convert()
        if self.word("rewrite"):
            return self.rewrite()
        if self.word("insert"):
            self.expect("[")
            stream = self.stream()
            tokens = self.tokens_out(stream)
            self.expect("]")
            code = bytes([INSERT, stream]) + self.range()
            self.expect(";")
            if len(tokens) > 255:
                self.fail("too many tokens")
            return code + bytes([len(tokens)]) + tokens
        if self.word("delete"):
            code = bytes([DELETE, self.stream()]) + self.range()
            self.expect(";")
            return code
        if self.word("mark"):
            stream = self.stream()
            code = bytes([MARK, stream]) + self.range()
            self.expect("<")
            need, drop = self.features(stream)
            self.expect(";")
            # new value replaces others of its field
            for i, field in enumerate(self.streams[stream].fields):
                drop |= field if need >> i & 1 else 0
            return code + struct.pack("<II", need, drop)
        # lone test is an if with one case
        return bytes([IF]) + self.sized(self.case(self.test()[0]))

    def case(self, test):
        self.expect("->")
        return test + self.sized(self.statement())

    def program(self):
        code = b""
        while self.kind() != "end":
            if self.word("stream"):
                self.parse_stream()
            else:
                code += self.statement()
        return code


# Offsets count from the start of the file
def compile_rules(text):
    first = Compiler(text)
    first.program()
    c = Compiler(text, [e for e, _ in first.uses.most_common()])  # frequent elements get the short codes
    code = c.program()

    names = {}
    text_data = bytearray()

    def offset(name):
        if name not in names:
            names[name] = HEADER_SIZE + len(text_data)
            text_data.extend(name.encode("utf-8") + b"\0")
        return names[name]

    streams = bytearray()
    for st in c.streams:
        streams += struct.pack("<HBBH", offset(st.name), st.numeric, len(st.features), len(st.entries))
        streams += b"".join(struct.pack("<H", offset(f)) for f in st.features)
        streams += b"".join(struct.pack("<HI", offset(n), f) for n, f in st.entries.items())
    elements = bytearray()
    for kind, stream, name, need, ban in c.elements:
        value = struct.pack("<f", need) if kind == MATCH_VALUE else struct.pack("<I", need)
        elements += struct.pack("<BBH", kind, stream, offset(name) if name else 0) + value + struct.pack("<I", ban)
    at_streams = HEADER_SIZE + len(text_data)
    at_elements = at_streams + len(streams)
    at_code = at_elements + len(elements)
    if at_code > 0xFFFF:
        raise DeltaError("too many names")
    head = struct.pack("<4sBBBBHHHHI", MAGIC, VERSION, len(c.streams), len(c.pointers), 0, at_streams, at_elements, at_code, 0,
                       at_code + len(code))
    return bytes(head + text_data + streams + elements + code)


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as f:
        source = f.read()
    try:
        blob = compile_rules(source)
    except DeltaError as e:
        sys.exit(f"{sys.argv[1]}: {e}")
    with open(sys.argv[2], "wb") as f:
        f.write(blob)
    print(f"packed {len(source.encode())} bytes of rules into {len(blob)}")
