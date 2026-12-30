
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(x3daudio1_0
    SOURCES x3daudio.c
    DEFINITIONS X3DAUDIO1_VER=0 XAUDIO2_VER=0)
