
add_executable(wer_apitest
    ApplicationErrorEvent.c
    testlist.c)
set_module_type(wer_apitest win32cui)
add_importlibs(wer_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET wer_apitest)
