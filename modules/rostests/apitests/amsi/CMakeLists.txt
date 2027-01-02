spec2def(amsi_provider.dll amsi_provider.spec)
add_library(amsi_provider MODULE amsi_provider.c ${CMAKE_CURRENT_BINARY_DIR}/amsi_provider.def)
set_module_type(amsi_provider win32dll)
add_importlibs(amsi_provider msvcrt kernel32 ntdll)

add_executable(amsi_apitest amsi.c testlist.c)
set_module_type(amsi_apitest win32cui)
target_link_libraries(amsi_apitest uuid)
add_importlibs(amsi_apitest ole32 advapi32 msvcrt kernel32)
add_dependencies(amsi_apitest psdk amsi_provider)

add_rostests_file(TARGET amsi_apitest)
add_rostests_file(TARGET amsi_provider)
