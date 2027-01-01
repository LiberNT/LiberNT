
spec2def(dmime.dll dmime.spec)

list(APPEND SOURCE
    audiopath.c
    ../dmusic/band.c
    dmime_main.c
    ../dmusic/dmobject.c
    graph.c
    lyricstrack.c
    markertrack.c
    midi.c
    paramcontroltrack.c
    performance.c
    segment.c
    segmentstate.c
    segtriggertrack.c
    seqtrack.c
    sysextrack.c
    tempotrack.c
    timesigtrack.c
    ../dmusic/wave.c
    wavetrack.c)

add_library(dmime MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/dmime_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dmime.def)

add_idl_reg_scripts(dmime registry dmime.idl)
set_module_type(dmime win32dll)
target_include_directories(dmime PRIVATE ${LIBERNT_SOURCE_DIR}/dll/directx/wine/dmusic)
target_link_libraries(dmime dxguid uuid wine wine_dll_register wine_dll_canunload)
add_delay_importlibs(dmime msacm32)
add_importlibs(dmime dsound ole32 user32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dmime DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(dmime) # CORE-5743: No CONST_VTABLE
