add_executable(frameworkudk_apitest GuardRect.c TextInput.c testlist.c)
set_module_type(frameworkudk_apitest win32cui)
add_importlibs(frameworkudk_apitest d2d1 d3d11 ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET frameworkudk_apitest)
