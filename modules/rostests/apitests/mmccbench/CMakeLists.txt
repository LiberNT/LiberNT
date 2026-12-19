
include_directories(${REACTOS_SOURCE_DIR}/base/applications/cmdutils/mmccbench)

add_executable(mmccbench_apitest
    ErrorPathCleanup.c
    testlist.c)

set_module_type(mmccbench_apitest win32cui)
add_importlibs(mmccbench_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET mmccbench_apitest)
