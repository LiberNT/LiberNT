spec2def(amsi.dll amsi.spec ADD_IMPORTLIB)

add_library(amsi MODULE amsi.c ${CMAKE_CURRENT_BINARY_DIR}/amsi.def)
set_module_type(amsi win32dll)
target_link_libraries(amsi uuid)
add_importlibs(amsi userenv ole32 advapi32 msvcrt kernel32 ntdll)
add_dependencies(amsi psdk)
add_cd_file(TARGET amsi DESTINATION libernt/system32 FOR all)
