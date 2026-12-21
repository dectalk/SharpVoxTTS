CC ?= cc
CXX ?= g++
ROOT := ../..
TARGET ?= native

BUILD := build
OBJ := $(BUILD)/obj/$(TARGET)
BIN := sharpvox-gui
PYTHON ?= python3

ifeq ($(TARGET),windows)
CC := x86_64-w64-mingw32-gcc
CXX := x86_64-w64-mingw32-g++
WIN_DEPS ?= build/win-deps
BIN := sharpvox-gui.exe
WX_CONFIG := $(WIN_DEPS)/bin/wx-config
LDLIBS := $(shell $(WX_CONFIG) --libs core,base) -static -static-libgcc -static-libstdc++ -pthread
WINDRES ?= x86_64-w64-mingw32-windres
WX_RC := $(WIN_DEPS)/include/wx-3.4/wx/msw/wx.rc
WX_RC_FLAGS := $(filter -I% -D%,$(shell $(WX_CONFIG) --cxxflags))
RES_OBJ := $(OBJ)/wx_rc.o
else
WX_CONFIG ?= wx-config
LDLIBS := $(shell $(WX_CONFIG) --libs core,base) -pthread -ldl -lm
endif

CFLAGS := -std=c11 -ffp-contract=fast -O2 -Wall -MMD -MP -I$(ROOT)/include
CXXFLAGS := -std=c++17 -O2 -Wall -pthread -MMD -MP -I$(ROOT)/include $(shell $(WX_CONFIG) --cxxflags)

ENGINE_SRCS := $(ROOT)/platform/lib/SharpVox.cpp $(wildcard $(ROOT)/src/*.cpp) $(wildcard $(ROOT)/src/*.c)
ENGINE_OBJS := $(patsubst $(ROOT)/%.c,$(OBJ)/engine/%.c.o,$(patsubst $(ROOT)/%.cpp,$(OBJ)/engine/%.cpp.o,$(ENGINE_SRCS)))
GUI_OBJS := $(OBJ)/Main.o

ASSETS := $(wildcard $(ROOT)/data/assets/*)
ASSETS_TAR := $(BUILD)/sharpvox_assets.tar
ASSETS_OBJ := $(OBJ)/assets.o
ifeq ($(TARGET),windows)
ASSETS_DEF := -DSHARPVOX_ASSETS_PATH='"$(ASSETS_TAR)"'
else
ASSETS_DEF := -DSHARPVOX_ASSETS_PATH='"$(abspath $(ASSETS_TAR))"'
endif

OBJS := $(GUI_OBJS) $(ENGINE_OBJS) $(ASSETS_OBJ)
ifeq ($(TARGET),windows)
OBJS += $(RES_OBJ)
endif

.PHONY: all clean
.DELETE_ON_ERROR:

all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(OBJ)/Main.o: Main.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Engine sources stay free of wx flags
$(OBJ)/engine/%.c.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/engine/%.cpp.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++17 -O2 -Wall -MMD -MP -I$(ROOT)/include -c $< -o $@

$(ASSETS_TAR): $(ASSETS) $(ROOT)/data/pack.py
	@mkdir -p $(dir $@)
	$(PYTHON) $(ROOT)/data/pack.py $@ $(ASSETS)

$(ASSETS_OBJ): $(ROOT)/data/assets.S $(ASSETS_TAR)
	@mkdir -p $(dir $@)
	$(CXX) -c $< $(ASSETS_DEF) -o $@

ifeq ($(TARGET),windows)
$(RES_OBJ): $(WX_RC)
	@mkdir -p $(dir $@)
	$(WINDRES) $(WX_RC_FLAGS) $< $@
endif

clean:
	rm -rf $(BUILD) $(BIN)

-include $(OBJS:.o=.d)
