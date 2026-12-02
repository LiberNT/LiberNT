
list(APPEND SOURCE
    sethc.cpp)

add_executable(sethc ${SOURCE} sethc.rc)
set_module_type(sethc win32gui UNICODE)
target_link_libraries(sethc shellframe uuid cpprt)
add_importlibs(sethc user32 gdi32 gdiplus comctl32 shell32 msvcrt kernel32 ntdll)
add_cd_file(TARGET sethc DESTINATION reactos/system32 FOR all)
