CC       := cc
CXX      := g++
# -MMD -MP emits .d header dependency files so edits to include/ trigger rebuilds
CFLAGS   := -std=c11 -ffp-contract=fast -O2 -Wall -Wextra -Iinclude -fPIC -MMD -MP -DBLD_SHARPVOX
CXXFLAGS := -std=c++11 -O2 -Wall -Wextra -Iinclude -fPIC -MMD -MP -DBLD_SHARPVOX
LDFLAGS  :=
LDLIBS   := -lm

UNAME := $(shell uname)
CLI_CXXFLAGS := $(CXXFLAGS)
CLI_LDLIBS   := $(LDLIBS)

# Data files linked into the binary as one tar, override for constrained targets
ASSETS ?= $(sort $(notdir $(wildcard data/assets/*)))
ASSETS_TAR := build/assets.tar

# Library sources (all files shared by both targets)
LIB_SRCS := \
    src/Synthesizer.c \
    src/SynthData.c \
    src/IdentityProfiles.c \
    src/Tables.c \
    src/PitchInterpolator.c \
    src/AudioProcessor.c \
    src/SpeechRenderer.c \
    src/TtsEngine.cpp \
    src/Phonemizer.cpp \
    src/LetterToSoundFlite.c \
    src/AssetArchive.c \
    src/DictionaryReader.c \
    src/LibraryDataSymbols.c \
    src/stb_ds.c \
    src/HeteronymResolver.c \
    src/TextCommands.c \
    src/KlattschParser.c \
    src/VoicePresets.c \
    src/JapaneseParser.c \
    src/JapaneseTokenizer.c \
    src/JapaneseAccent.c \
    src/PortugueseParser.c \
    src/SpanishParser.c \
    src/JapaneseDict.c \
    src/JapaneseNumbers.c \
    src/PortugueseNumbers.c \
    src/RomanceNormalizer.c \
    src/EnglishNormalizer.c \
    src/EnglishWords.c \
    src/EnglishSpelling.c \
    src/TextTokenizer.c \
    src/SpanishNumbers.c \
    src/Helpers.c \
    src/Language.c \
    src/VoiceData.c \
    src/Frame.c

ASSETS_SRC := data/assets.S
ASSETS_DEF := -DSHARPVOX_ASSETS_PATH='"$(abspath $(ASSETS_TAR))"'

LIB_OBJS := $(patsubst %.c,%.c.o,$(patsubst %.cpp,%.cpp.o,$(LIB_SRCS))) $(ASSETS_SRC:.S=.o)

# CLI sources
CLI_SRCS := \
    platform/cli/Main.cpp \
    platform/cli/WavWriter.cpp

ifeq ($(UNAME), Linux)
CLI_SRCS     += platform/cli/AlsaPlayer.cpp
CLI_CXXFLAGS := $(CXXFLAGS) -DHAVE_ALSA
CLI_LDLIBS   := $(LDLIBS) -lasound
endif

CLI_OBJS := $(CLI_SRCS:.cpp=.o)

# Shared library sources
SHLIB_SRCS := platform/lib/SharpVox.cpp platform/lib/DTCompat.cpp
SHLIB_OBJS := $(SHLIB_SRCS:.cpp=.o)

# Output targets
CLI_BIN    := sharpvox
SHLIB      := libsharpvox.so
ARCHIVE    := libsharpvox.a

TEST_SRCS := tests/DumpStages.cpp
TEST_BIN  := tests/dump_stages
TIMING_PROBE_SRCS := tests/MidiTimingProbe.cpp
TIMING_PROBE_BIN  := tests/midi_timing_probe

# WASM sources (same engine + speaker + wasm interop)
WASM_SRCS := $(LIB_SRCS) \
    platform/lib/SharpVox.cpp \
    platform/wasm/SharpVoxWasm.cpp

WASM_OUT  := platform/wasm/wwwroot/js/sharpvox.js

EMCC      := em++
EMCCFLAGS := -std=c++17 -O2 -Iinclude -DSHARPVOX_SAMPLED_GLOT \
    --bind \
    -fwasm-exceptions \
    -sALLOW_MEMORY_GROWTH=1 \
    -sINITIAL_MEMORY=134217728 \
    -sSTACK_SIZE=2097152 \
    -sMODULARIZE=1 \
    -sEXPORT_NAME=SharpVoxModule \
    -sEXPORTED_RUNTIME_METHODS=['UTF8ToString'] \
    -sEXPORT_ES6=1 \
    -sENVIRONMENT=web

.PHONY: FORCE all cli lib tests timing-probe wasm wasm-host clean

all: cli lib

FORCE:

tests: $(TEST_BIN)

timing-probe: $(TIMING_PROBE_BIN)

$(TEST_BIN): $(LIB_OBJS) $(TEST_SRCS)
	$(CXX) $(CXXFLAGS) $(TEST_SRCS) $(LIB_OBJS) $(LDLIBS) -o $@

$(TIMING_PROBE_BIN): $(LIB_OBJS) platform/lib/SharpVox.o $(TIMING_PROBE_SRCS)
	$(CXX) $(CXXFLAGS) $(TIMING_PROBE_SRCS) $(LIB_OBJS) platform/lib/SharpVox.o $(LDLIBS) -o $@

cli: $(CLI_BIN)

lib: $(SHLIB) $(ARCHIVE)

$(CLI_BIN): $(LIB_OBJS) $(CLI_OBJS)
	$(CXX) $(LDFLAGS) $^ $(CLI_LDLIBS) -o $@

$(SHLIB): $(LIB_OBJS) $(SHLIB_OBJS)
	$(CXX) -shared -fPIC $(LDFLAGS) $^ $(LDLIBS) -o $@

$(ARCHIVE): $(LIB_OBJS)
	ar rcs $@ $^

# The stamp rebuilds the tar when the ASSETS list changes
build/assets.list: FORCE
	@mkdir -p build
	@echo '$(ASSETS)' | cmp -s - $@ || echo '$(ASSETS)' > $@

$(ASSETS_TAR): build/assets.list data/pack.py $(addprefix data/assets/,$(ASSETS))
	python3 data/pack.py $@ $(addprefix data/assets/,$(ASSETS))

$(ASSETS_SRC:.S=.o): $(ASSETS_SRC) $(ASSETS_TAR)
	$(CXX) $(CXXFLAGS) $(ASSETS_DEF) -c $< -o $@

# CLI objects use CLI_CXXFLAGS (adds -DHAVE_ALSA on Linux)
platform/cli/%.o: platform/cli/%.cpp
	$(CXX) $(CLI_CXXFLAGS) -c $< -o $@

# Pattern rules, objects keep the source extension so a .c and .cpp of one name can coexist
%.c.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

%.cpp.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Shared-library objects need -fPIC
platform/lib/%.o: platform/lib/%.cpp
	$(CXX) $(CXXFLAGS) -fPIC -c $< -o $@

-include $(LIB_OBJS:.o=.d) $(CLI_OBJS:.o=.d) $(SHLIB_OBJS:.o=.d)

wasm: $(ASSETS_TAR)
	$(EMCC) $(EMCCFLAGS) $(ASSETS_DEF) $(WASM_SRCS) $(ASSETS_SRC) \
		-o $(WASM_OUT)
	cksum platform/wasm/wwwroot/js/sharpvox.wasm | cut -d' ' -f1 > platform/wasm/wwwroot/js/build.txt

wasm-host: wasm
	python3 -m http.server 8080 --directory platform/wasm/wwwroot

clean:
	rm -f $(LIB_OBJS) $(CLI_OBJS) $(SHLIB_OBJS) $(CLI_BIN) $(SHLIB) $(ARCHIVE)
	rm -f $(LIB_OBJS:.o=.d) $(CLI_OBJS:.o=.d) $(SHLIB_OBJS:.o=.d)
	rm -rf $(FP_BUILD_DIR)
	rm -f $(WASM_OUT) platform/wasm/wwwroot/js/sharpvox.wasm platform/wasm/wwwroot/js/build.txt
	rm -f $(TIMING_PROBE_BIN) $(ASSETS_TAR) build/assets.list
