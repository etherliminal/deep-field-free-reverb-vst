#!/usr/bin/make -f
# Deep Field — EtherLiminal deep space reverb
#
#   Windows (FL Studio) build from WSL/Linux:   make win
#   Native build (needs X11/GL dev headers):    make
#
# Output goes to ./bin (VST3 bundle, CLAP, and a standalone .exe for testing on Windows).
# DPF is the git submodule in ./dpf: clone with --recursive, or run
#   git submodule update --init --recursive

NAME = DeepField

FILES_DSP = DeepFieldPlugin.cpp
FILES_UI  = DeepFieldUI.cpp

DPF_PATH       = dpf
DPF_BUILD_DIR  = build$(if $(filter true,$(WINDOWS)),-win)
DPF_TARGET_DIR = bin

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

all: $(TARGETS)

win:
	$(MAKE) CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ AR=x86_64-w64-mingw32-ar \
	        WINDRES=x86_64-w64-mingw32-windres WINDOWS=true NOOPT=false all

.PHONY: win
