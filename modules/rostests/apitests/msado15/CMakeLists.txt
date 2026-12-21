add_executable(msado15_apitest Command.c Connection.c testlist.c)
target_sources(msado15_apitest PRIVATE Stream.c)
target_link_libraries(msado15_apitest wine uuid ${PSEH_LIB})
set_module_type(msado15_apitest win32cui)
add_importlibs(msado15_apitest oleaut32 ole32 msvcrt kernel32)
add_rostests_file(TARGET msado15_apitest)

target_sources(msado15_apitest PRIVATE Parameters.c)
