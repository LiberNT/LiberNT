
include(../xaudio2_9/xaudio2.cmake)

add_xaudio2_module(xaudio2_7 REGISTER
    SOURCES x3daudio.c xapo.c xapofx.c xaudio_allocator.c xaudio_dll.c
    DEFINITIONS XAUDIO2_VER=7
    IMPORTS advapi32 ole32 user32)
