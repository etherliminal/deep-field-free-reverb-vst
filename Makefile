#!/usr/bin/make -f
# Deep Field — EtherLiminal deep space reverb
#
#   Windows (FL Studio) build from WSL/Linux:   make win
#   Linux build (needs X11/GL dev headers):     make          (VST3, CLAP, LV2)
#   macOS build, Intel + Apple Silicon:         make macos-universal-10.15   (VST3, CLAP, AU)
#
# Output goes to ./bin (VST3 bundle, CLAP, and a standalone .exe for testing on Windows).
# DPF is the git submodule in ./dpf: clone with --recursive, or run
#   git submodule update --init --recursive

NAME = DeepField

FILES_DSP = DeepFieldPlugin.cpp
FILES_UI  = DeepFieldUI.cpp

DPF_PATH       = dpf
DPF_BUILD_DIR  = build
DPF_TARGET_DIR = bin

# The Windows build keeps its objects apart from native ones (build-win/, and dpf/build-win/ for DPF's own library),
# so Windows and Linux builds can share a checkout. Both write to bin/, though: see README.md.
ifeq ($(WINDOWS),true)
BUILD_DIR_SUFFIX = -win
export BUILD_DIR_SUFFIX
endif

ifeq ($(wildcard $(DPF_PATH)/Makefile.plugins.mk),)
$(error DPF is missing from ./$(DPF_PATH): run "git submodule update --init --recursive")
endif

include $(DPF_PATH)/Makefile.plugins.mk

# keep std::isfinite-style checks meaningful and avoid assuming no NaNs anywhere
BUILD_CXX_FLAGS += -fno-finite-math-only

TARGETS = vst3 clap
ifeq ($(WINDOWS),true)
TARGETS += jack
endif
ifeq ($(MACOS),true)
TARGETS += au
endif
ifeq ($(LINUX),true)
TARGETS += lv2
# carry the C++ runtime inside the plugin, so it doesn't depend on the host system's libstdc++ version
LINK_FLAGS += -static-libgcc -static-libstdc++
endif

all: $(TARGETS)
ifeq ($(LINUX),true)
	@$(MAKE) -C $(DPF_PATH)/utils/lv2-ttl-generator
	@$(DPF_PATH)/utils/generate-ttl.sh $(DPF_TARGET_DIR)
endif

ifeq ($(MACOS),true)
# Info.plist of the Mac VST3 and CLAP bundles. DPF's generic one says studio.kx.distrho.DeepField, version 1.0; these
# explicit rules take precedence over its pattern rule. (DPF writes the Audio Unit's itself, from the plugin's info.)
DEEPFIELD_VERSION := $(shell sed -n 's/.*d_version(\([0-9]*\), \([0-9]*\), \([0-9]*\)).*/\1.\2.\3/p' DeepFieldPlugin.hpp)
$(TARGET_DIR)/$(NAME).vst3/Contents/Info.plist $(TARGET_DIR)/$(NAME).clap/Contents/Info.plist: macos/Info.plist DeepFieldPlugin.hpp
	-@mkdir -p $(dir $@)
	$(SILENT)sed -e "s/@NAME@/$(NAME)/" -e "s/@VERSION@/$(DEEPFIELD_VERSION)/" \
	    -e "s/@FORMAT@/$(subst .,,$(suffix $(patsubst %/Contents/Info.plist,%,$@)))/" $< > $@
endif

win:
	$(MAKE) CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ AR=x86_64-w64-mingw32-ar \
	        WINDRES=x86_64-w64-mingw32-windres WINDOWS=true NOOPT=false all

.PHONY: win
