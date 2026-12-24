
list(APPEND SOURCE
    copy.c
    options.c
    output.c
    robocopy.c
    tree.c)

add_executable(robocopy ${SOURCE} robocopy.rc)
set_module_type(robocopy win32cui UNICODE)
add_importlibs(robocopy lntcmd advapi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET robocopy DESTINATION reactos/system32 FOR all)
