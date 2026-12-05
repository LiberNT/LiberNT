
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xaudio2_0 REGISTER
    SOURCES xapo.c xaudio_allocator.c xaudio_dll.c
    DEFINITIONS XAUDIO2_VER=0
    IMPORTS advapi32 ole32 user32)
