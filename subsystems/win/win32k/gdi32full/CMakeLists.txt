
add_subdirectory(d3dkmt)

spec2def(gdi32full.dll gdi32full.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    dc.c
    printerdc.c
    emfdc.c
    enhmetafile.c
    icm.c
    metadc.c
    metafile.c
    objects.c
    opengl.c
    langpack.c
    text.c
    uniscribe/bidi.c
    uniscribe/bracket.c
    uniscribe/breaking.c
    uniscribe/direction.c
    uniscribe/fallback_cache.c
    uniscribe/indic.c
    uniscribe/indicsyllable.c
    uniscribe/linebreak.c
    uniscribe/mirror.c
    uniscribe/opentype.c
    uniscribe/shape.c
    uniscribe/shaping.c
    uniscribe/usp10.c
    engsem.c
    lntexports.c
    notimpl.c
    privexports.c
    stubs.c)

add_library(gdi32full MODULE
    ${SOURCE}
    gdi32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/gdi32full_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/gdi32full.def)

set_module_type(gdi32full win32dll UNICODE ENTRYPOINT DllMain 12)
set_wine_module(gdi32full)
target_compile_definitions(gdi32full PRIVATE __WINESRC__ _GDI32_ _W32KCLIENT_)
target_link_libraries(gdi32full gdi32full_d3dkmt w32kclient wine uuid ${PSEH_LIB} oldnames)
add_delay_importlibs(gdi32full winspool)
add_importlibs(gdi32full user32 advapi32 win32u msvcrt kernel32 ntdll)
add_cd_file(TARGET gdi32full DESTINATION libernt/system32 FOR all)
