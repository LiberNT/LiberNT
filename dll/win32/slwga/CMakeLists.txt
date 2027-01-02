spec2def(slwga.dll slwga.spec ADD_IMPORTLIB)

add_library(slwga MODULE slwga.c ${CMAKE_CURRENT_BINARY_DIR}/slwga.def)
set_module_type(slwga win32dll)
add_importlibs(slwga msvcrt kernel32 ntdll)
add_cd_file(TARGET slwga DESTINATION libernt/system32 FOR all)
