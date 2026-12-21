list(APPEND SOURCE
    IsWellFormedTag.c
    testlist.c)

add_executable(bcp47mrm_apitest ${SOURCE})
set_module_type(bcp47mrm_apitest win32cui)
add_importlibs(bcp47mrm_apitest msvcrt kernel32)
add_rostests_file(TARGET bcp47mrm_apitest)
