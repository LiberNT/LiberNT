
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(x3daudio1_1
    SOURCES x3daudio.c
    DEFINITIONS X3DAUDIO1_VER=1 XAUDIO2_VER=1)
