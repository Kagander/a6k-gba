LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)

LOCAL_MODULE    := gbacam
LOCAL_SRC_FILES := android/gbacam_jni.c android/probe.c
LOCAL_CFLAGS    := -std=gnu99 -O2 -Wall -mcpu=cortex-a5 -mfpu=vfpv3-d16 -mfloat-abi=softfp
LOCAL_ARM_MODE  := arm
LOCAL_LDLIBS    := -llog -ljnigraphics -lm

include $(BUILD_SHARED_LIBRARY)
