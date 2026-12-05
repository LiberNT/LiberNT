
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xapofx1_2
    SOURCES xapo.c xapofx.c xaudio_allocator.c
    DEFINITIONS XAPOFX1_VER=2 XAUDIO2_VER=3
    IMPORTS ole32)
