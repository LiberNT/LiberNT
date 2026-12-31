
spec2def(gdi32.dll gdi32.spec ADD_IMPORTLIB)

add_library(gdi32 MODULE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/gdi32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/gdi32.def)

set_module_type(gdi32 win32dll UNICODE ENTRYPOINT DllMain 12)
add_importlibs(gdi32 win32u kernel32 ntdll)
add_dependencies(gdi32 gdi32full win32u)
if(MSVC)
    # dxcore exports the targets by ordinal only, so its import library lacks these names
    spec2def_import_forwarded_names(gdi32 dxcore)
endif()
add_cd_file(TARGET gdi32 DESTINATION libernt/system32 FOR all)
