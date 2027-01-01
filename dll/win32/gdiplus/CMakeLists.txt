
add_definitions(
    -D_USE_MATH_DEFINES
    -Dwcsicmp=_wcsicmp
    -Dfmin=min
    -Dfmax=max
    -Dfminf=min
    -Dfmaxf=max
)

spec2def(gdiplus.dll gdiplus.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    brush.c
    customlinecap.c
    font.c
    gdiplus.c
    graphics.c
    graphicspath.c
    image.c
    imageattributes.c
    matrix.c
    metafile.c
    pathiterator.c
    pen.c
    region.c
    stringformat.c)

list(APPEND PCH_SKIP_SOURCE
    guid.c
    ${CMAKE_CURRENT_BINARY_DIR}/gdiplus_stubs.c)

add_library(gdiplus MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    gdiplus.rc
    ${CMAKE_CURRENT_BINARY_DIR}/gdiplus.def)

if(MSVC)
    target_compile_options(gdiplus PRIVATE
        /wd4146 # Disable warning C4146: unary minus operator applied to unsigned type, result still unsigned
        /wd4267 # Disable warning C4267: 'return': conversion from 'size_t' to 'UINT', possible loss of data
        /wd4305 # Disable warning C4305: '=': truncation from 'double' to 'REAL'
        /wd4334 # Disable warning C4334: '<<': result of 32-bit shift implicitly converted to 64 bits (was 64-bit shift intended?)
    )
elseif(WOW64_I386_RUNTIME)
    target_compile_options(gdiplus PRIVATE -msse2 -mfpmath=sse)
elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND ARCH STREQUAL "amd64")
    # Clang SLP can combine scalar divisions into DIVPS with 0/0 in unused
    # lanes, raising invalid operation when callers enable floating-point traps.
    target_compile_options(gdiplus PRIVATE $<$<COMPILE_LANGUAGE:C>:-fno-slp-vectorize>)

    # Even without SLP, Clang can round one coordinate with CVTTPS2DQ.
    # Unused lanes can contain NaNs when GdipCloneBitmapArea runs.
    set_property(SOURCE image.c APPEND PROPERTY COMPILE_OPTIONS -ffp-exception-behavior=maytrap)
endif()

set_module_type(gdiplus win32dll)
target_link_libraries(gdiplus wine uuid)
add_delay_importlibs(gdiplus mlang windowscodecs)
add_importlibs(gdiplus msvcrt shlwapi oleaut32 ole32 user32 gdi32 kernel32 ntdll)

add_cd_file(TARGET gdiplus DESTINATION libernt/system32 FOR all)

add_cd_file(TARGET gdiplus DESTINATION libernt/winsxs/${WINARCH}_microsoft.windows.gdiplus_6595b64144ccf1df_1.1.7601.23038_none_deadbeef FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/${WINARCH}_microsoft.windows.gdiplus_6595b64144ccf1df_1.1.7601.23038_none_deadbeef.manifest DESTINATION libernt/winsxs/manifests FOR all)

add_cd_file(TARGET gdiplus DESTINATION libernt/winsxs/${WINARCH}_microsoft.windows.gdiplus_6595b64144ccf1df_1.0.14393.0_none_deadbeef FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/${WINARCH}_microsoft.windows.gdiplus_6595b64144ccf1df_1.0.14393.0_none_deadbeef.manifest DESTINATION libernt/winsxs/manifests FOR all)
set_wine_module_FIXME(gdiplus) # CORE-5743: No ARRAY_SIZE macro
