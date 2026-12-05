
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xapofx1_4
    SOURCES xapo.c xapofx.c xaudio_allocator.c
    DEFINITIONS XAPOFX1_VER=4 XAUDIO2_VER=6
    IMPORTS ole32)
