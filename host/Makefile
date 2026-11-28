# Builds the host test runner: the frontend plus gpSP's interpreter, natively for this Mac.
#   make -C host            -> host/build/gbarun
# The core lives in jni/core/gpsp (fetched by setup.sh).

ROOT     := $(abspath ..)
CORE_DIR := $(ROOT)/jni/core/gpsp
FE_DIR   := $(ROOT)/jni/frontend
OUT      := build
# Interpreter only: gpSP's arm64 recompiler stub uses ELF-only directives and does not
# assemble on macOS.
HAVE_DYNAREC :=
include $(CORE_DIR)/Makefile.common

CC  ?= cc
CXX ?= c++
FLAGS   := -O2 -g -DINLINE=inline -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 $(INCFLAGS) -I$(FE_DIR) -w
CFLAGS  := $(FLAGS) -std=gnu99
CXXFLAGS:= $(FLAGS) -std=c++11 -fno-exceptions -fno-rtti
ASFLAGS := $(FLAGS) -I$(CORE_DIR)

FE_SRC  := $(FE_DIR)/frontend.c $(FE_DIR)/scale.c gbarun.c

OBJS := $(patsubst $(ROOT)/%,$(OUT)/%.o,$(SOURCES_C) $(SOURCES_CC) $(SOURCES_ASM) $(abspath $(FE_SRC)))

$(OUT)/gbarun: $(OBJS)
	$(CXX) -o $@ $^

$(OUT)/%.c.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/%.cc.o: $(ROOT)/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/%.S.o: $(ROOT)/%.S
	@mkdir -p $(dir $@)
	cd $(CORE_DIR) && $(CC) $(ASFLAGS) -c $< -o $(abspath $@)

clean:
	rm -rf $(OUT)

.PHONY: clean
