LOCAL_PATH := $(call my-dir)

# One library: the gpSP core (with its ARM dynarec compiled in; the gpsp_drc option turns
# it on or off at load), the portable frontend and the Android glue.
# Relative to LOCAL_PATH: ndk-build resolves LOCAL_SRC_FILES against it.
CORE_DIR     := core/gpsp
CPU_ARCH     := arm
HAVE_DYNAREC := 1
include $(LOCAL_PATH)/$(CORE_DIR)/Makefile.common

include $(CLEAR_VARS)
LOCAL_MODULE    := gbacam
LOCAL_SRC_FILES := $(SOURCES_C) $(SOURCES_ASM) $(SOURCES_CC) \
                   frontend/frontend.c frontend/scale.c \
                   android/gbacam_jni.c android/emu_thread.c android/probe.c
LOCAL_C_INCLUDES := $(LOCAL_PATH)/frontend $(LOCAL_PATH)/$(CORE_DIR) $(LOCAL_PATH)/$(CORE_DIR)/libretro \
                    $(LOCAL_PATH)/$(CORE_DIR)/libretro/libretro-common/include
LOCAL_CFLAGS    := -O2 -Wall -mcpu=cortex-a5 -mfpu=vfpv3-d16 -mfloat-abi=softfp \
                   -DINLINE=inline -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 \
                   -DARM_ARCH -DMMAP_JIT_CACHE -DHAVE_DYNAREC \
                   -Wno-unused-variable -Wno-unused-function -Wno-strict-aliasing \
                   -Wno-maybe-uninitialized -Wno-unused-but-set-variable
LOCAL_CONLYFLAGS := -std=gnu99
LOCAL_CPPFLAGS  := -std=c++11 -fno-exceptions -fno-rtti
LOCAL_ASFLAGS   := -I$(LOCAL_PATH)/$(CORE_DIR)
LOCAL_ARM_MODE  := arm
LOCAL_LDLIBS    := -llog -ljnigraphics -lm
LOCAL_DISABLE_FATAL_LINKER_WARNINGS := true
include $(BUILD_SHARED_LIBRARY)
