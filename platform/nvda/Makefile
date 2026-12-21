ifeq ($(origin CC),default)
CC := x86_64-w64-mingw32-gcc
endif
ifeq ($(origin CXX),default)
CXX := x86_64-w64-mingw32-g++
endif
CFLAGS   := -std=c11 -ffp-contract=fast -O2 -Wall -I../../include -MMD -MP
CXXFLAGS := -std=c++11 -O2 -Wall -I../../include \
            -DSHARPVOX_CAPI_EXPORTS -MMD -MP
LDFLAGS  :=
LDLIBS   := -lm -static

ROOT  := ../..
BDIR  := build

LIB_SRCS := \
    $(ROOT)/src/Synthesizer.c \
    $(ROOT)/src/SynthData.c \
    $(ROOT)/src/IdentityProfiles.c \
    $(ROOT)/src/Tables.c \
    $(ROOT)/src/PitchInterpolator.c \
    $(ROOT)/src/AudioProcessor.c \
    $(ROOT)/src/SpeechRenderer.c \
    $(ROOT)/src/TtsEngine.cpp \
    $(ROOT)/src/Phonemizer.cpp \
    $(ROOT)/src/LetterToSoundFlite.c \
    $(ROOT)/src/AssetArchive.c \
    $(ROOT)/src/DictionaryReader.c \
    $(ROOT)/src/LibraryDataSymbols.c \
    $(ROOT)/src/stb_ds.c \
    $(ROOT)/src/HeteronymResolver.c \
    $(ROOT)/src/TextCommands.c \
    $(ROOT)/src/KlattschParser.c \
    $(ROOT)/src/VoicePresets.c \
    $(ROOT)/src/JapaneseParser.c \
    $(ROOT)/src/JapaneseTokenizer.c \
    $(ROOT)/src/JapaneseAccent.c \
    $(ROOT)/src/PortugueseParser.c \
    $(ROOT)/src/SpanishParser.c \
    $(ROOT)/src/JapaneseDict.c \
    $(ROOT)/src/JapaneseNumbers.c \
    $(ROOT)/src/PortugueseNumbers.c \
    $(ROOT)/src/RomanceNormalizer.c \
    $(ROOT)/src/EnglishNormalizer.c \
    $(ROOT)/src/EnglishWords.c \
    $(ROOT)/src/EnglishSpelling.c \
    $(ROOT)/src/TextTokenizer.c \
    $(ROOT)/src/SpanishNumbers.c \
    $(ROOT)/src/Helpers.c \
    $(ROOT)/src/Language.c \
    $(ROOT)/src/VoiceData.c \
    $(ROOT)/src/Frame.c

WRAP_SRCS := \
    $(ROOT)/platform/lib/SharpVox.cpp

ALL_SRCS := $(LIB_SRCS) $(WRAP_SRCS) sharpvox_capi.cpp
OBJS     := $(addprefix $(BDIR)/, $(notdir $(patsubst %.c,%.c.o,$(patsubst %.cpp,%.cpp.o,$(ALL_SRCS))))) $(BDIR)/assets.o

ASSETS     ?= $(sort $(notdir $(wildcard $(ROOT)/data/assets/*)))
ASSETS_TAR := $(BDIR)/assets.tar

DLL := sharpvox.dll

.PHONY: all clean

all: $(DLL)

$(DLL): $(OBJS)
	$(CXX) -shared -o $@ $^ $(LDFLAGS) $(LDLIBS)

# lib sources
$(BDIR)/%.c.o: $(ROOT)/src/%.c
	@mkdir -p $(BDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BDIR)/%.cpp.o: $(ROOT)/src/%.cpp
	@mkdir -p $(BDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BDIR)/%.cpp.o: $(ROOT)/platform/lib/%.cpp
	@mkdir -p $(BDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BDIR)/%.cpp.o: %.cpp
	@mkdir -p $(BDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(ASSETS_TAR): $(ROOT)/data/pack.py $(addprefix $(ROOT)/data/assets/,$(ASSETS))
	@mkdir -p $(BDIR)
	python3 $(ROOT)/data/pack.py $@ $(addprefix $(ROOT)/data/assets/,$(ASSETS))

$(BDIR)/assets.o: $(ROOT)/data/assets.S $(ASSETS_TAR)
	$(CXX) -DSHARPVOX_ASSETS_PATH='"$(abspath $(ASSETS_TAR))"' -c $< -o $@

clean:
	rm -rf $(BDIR) $(DLL)

-include $(OBJS:.o=.d)
