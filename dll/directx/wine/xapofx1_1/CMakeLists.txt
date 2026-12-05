
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xapofx1_1
    SOURCES xapo.c xapofx.c xaudio_allocator.c
    DEFINITIONS XAPOFX1_VER=1 XAUDIO2_VER=2
    IMPORTS ole32)
