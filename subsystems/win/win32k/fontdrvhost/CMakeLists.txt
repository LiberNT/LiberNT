
list(APPEND SOURCE
    freetype.c
    host.c
    opentype.c)

add_executable(fontdrvhost ${SOURCE})
set_module_type(fontdrvhost win32gui UNICODE)
set_wine_module(fontdrvhost)
target_compile_definitions(fontdrvhost PRIVATE __WINESRC__ HAVE_FT2BUILD_H SONAME_LIBFREETYPE="freetype")
if(MSVC)
    target_compile_definitions(fontdrvhost PRIVATE typeof=__typeof__)
endif()
target_link_libraries(fontdrvhost freetype wine)
add_importlibs(fontdrvhost win32u msvcrt kernel32 ntdll)
add_cd_file(TARGET fontdrvhost DESTINATION libernt/system32 FOR all)
