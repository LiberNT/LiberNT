
spec2def(opengl32.dll opengl32.spec ADD_IMPORTLIB)

add_definitions(-D_OPENGL32_)

list(APPEND SOURCE
    thunks.c
    wgl.c)

list(APPEND UNIX_SOURCE
    icd.c
    present.c
    unix_thunks.c
    unix_wgl.c)

set_source_files_properties(${UNIX_SOURCE} PROPERTIES COMPILE_DEFINITIONS "WINE_UNIX_LIB;W32KAPI=")

add_library(opengl32 MODULE
    ${SOURCE}
    ${UNIX_SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/opengl32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/opengl32.def)

set_wine_module(opengl32)
target_compile_definitions(opengl32 PRIVATE __WINESRC__)
include_directories(BEFORE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_SOURCE_DIR}/subsystems/win/win32k/include)

set_module_type(opengl32 win32dll)
target_link_libraries(opengl32 wine)
add_importlibs(opengl32 user32 gdi32 advapi32 msvcrt kernel32 ntdll)
add_delay_importlibs(opengl32 glu32)
add_cd_file(TARGET opengl32 DESTINATION reactos/system32 FOR all)
