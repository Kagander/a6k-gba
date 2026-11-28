APP_ABI := armeabi-v7a
# NDK r16b's lowest platform is android-14. The manifest still says minSdkVersion 9;
# DoomCam showed that plain libc code built this way runs on the camera's Android 2.3.7.
APP_PLATFORM := android-14
NDK_TOOLCHAIN_VERSION := 4.9
APP_OPTIM := release
APP_STL := system
