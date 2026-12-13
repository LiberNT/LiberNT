add_executable(reg_apitest
    LoadUnload.c
    testlist.c)

target_include_directories(reg_apitest PRIVATE ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)
set_module_type(reg_apitest win32cui)
add_importlibs(reg_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET reg_apitest)
