
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xapofx1_5
    SOURCES xapo.c xapofx.c xaudio_allocator.c
    DEFINITIONS XAPOFX1_VER=5 XAUDIO2_VER=7
    IMPORTS ole32)
