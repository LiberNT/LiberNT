list(APPEND SOURCE
    common.c
    recognition.c
    services.c
    transliteration.c
    testlist.c)

add_executable(elscore_apitest ${SOURCE})
set_module_type(elscore_apitest win32cui)
add_importlibs(elscore_apitest msvcrt kernel32)
add_rostests_file(TARGET elscore_apitest)
