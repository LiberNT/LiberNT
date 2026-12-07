spec2def(rundll32_cdecl.dll rundll32_cdecl.spec)
add_library(rundll32_cdecl MODULE
    cdecldll.c
    ${CMAKE_CURRENT_BINARY_DIR}/rundll32_cdecl.def)
set_module_type(rundll32_cdecl win32dll UNICODE)
add_importlibs(rundll32_cdecl advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET rundll32_cdecl)

add_executable(rundll32_apitest cdecl.c wow64.c testlist.c)
set_module_type(rundll32_apitest win32cui)
add_importlibs(rundll32_apitest advapi32 msvcrt kernel32)
add_dependencies(rundll32_apitest rundll32_cdecl)
add_rostests_file(TARGET rundll32_apitest)
