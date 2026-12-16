spec2def(winbrand.dll winbrand.spec)

add_library(winbrand MODULE winbrand.c ${CMAKE_CURRENT_BINARY_DIR}/winbrand.def)
set_module_type(winbrand win32dll)
add_importlibs(winbrand advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET winbrand DESTINATION reactos/system32 FOR all)
