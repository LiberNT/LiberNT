add_executable(kbswitch_test KeyboardSwitch.c)
set_module_type(kbswitch_test win32cui UNICODE ENTRYPOINT ProbeEntry 0)
add_importlibs(kbswitch_test user32 msvcrt kernel32)
add_rostests_file(TARGET kbswitch_test)
