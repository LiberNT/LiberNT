
add_executable(notepad_apitest SaveAs.c testlist.c)
set_module_type(notepad_apitest win32cui)
add_importlibs(notepad_apitest user32 msvcrt kernel32)
add_rostests_file(TARGET notepad_apitest)
