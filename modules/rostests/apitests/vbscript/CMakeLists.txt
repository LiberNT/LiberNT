
list(APPEND SOURCE
    ArrayLifetime.c
    BuiltinArguments.c
    EngineClose.c
    JoinLength.c
    ObjectLifetime.c
    PropertyValue.c
    testlist.c)

add_executable(vbscript_apitest ${SOURCE})
target_link_libraries(vbscript_apitest uuid)
set_module_type(vbscript_apitest win32cui)
add_importlibs(vbscript_apitest ole32 oleaut32 msvcrt kernel32)
add_rostests_file(TARGET vbscript_apitest)
