
spec2def(wmadmod.dll wmadmod.spec)

set(WINEGSTREAMER_DIR ${REACTOS_SOURCE_DIR}/dll/directx/wine/winegstreamer)

list(APPEND SOURCE
    main.c
    transform.c
    wmacodec.c
    ffmpeg/aactab.c
    ffmpeg/ffcompat.c
    ffmpeg/wma.c
    ffmpeg/wma_common.c
    ffmpeg/wma_freqs.c
    ffmpeg/wmadec.c
    ffmpeg/wmaprodec.c
    ${WINEGSTREAMER_DIR}/wma_decoder.c
    ${WINEGSTREAMER_DIR}/wg_sample.c)

add_library(wmadmod MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/wmadmod_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wmadmod.def)

add_idl_reg_scripts(wmadmod registry wmadmod.idl)
target_include_directories(wmadmod BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${WINEGSTREAMER_DIR}/reactos ${WINEGSTREAMER_DIR})
target_compile_definitions(wmadmod PRIVATE __WINESRC__)
set_module_type(wmadmod win32dll)
target_link_libraries(wmadmod mfuuid dmoguids strmiids wmcodecdspuuid uuid wine wine_dll_canunload wine_dll_register oldnames)
add_importlibs(wmadmod mfplat msdmo ole32 user32 msvcrt kernel32 ntdll)
add_dependencies(wmadmod wineheaders dxsdk)
add_cd_file(TARGET wmadmod DESTINATION reactos/system32 FOR all)
set_wine_module(wmadmod)
