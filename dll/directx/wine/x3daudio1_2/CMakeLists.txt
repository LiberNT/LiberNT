
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(x3daudio1_2
    SOURCES x3daudio.c
    DEFINITIONS X3DAUDIO1_VER=2 XAUDIO2_VER=2)
