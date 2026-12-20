
spec2def(mpr_apitest.exe mpr_apitest.spec)

list(APPEND SOURCE
    WNetEnumError.c
    testlist.c)

add_executable(mpr_apitest ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/mpr_apitest.def)
set_target_properties(mpr_apitest PROPERTIES ENABLE_EXPORTS TRUE)
target_link_libraries(mpr_apitest wine ${PSEH_LIB})
set_module_type(mpr_apitest win32cui)
add_importlibs(mpr_apitest advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET mpr_apitest)
