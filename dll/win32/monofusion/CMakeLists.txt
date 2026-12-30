
spec2def(monofusion.dll monofusion.spec)

add_library(monofusion MODULE
    asmcache.c
    asmenum.c
    asmname.c
    assembly.c
    fusion.c
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/monofusion.def)

set_module_type(monofusion win32dll)
target_compile_definitions(monofusion PRIVATE __WINESRC__)
set_wine_module(monofusion)
target_link_libraries(monofusion uuid wine oldnames)
add_importlibs(monofusion bcrypt dbghelp shlwapi version user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET monofusion DESTINATION reactos/system32 FOR all)
