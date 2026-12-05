
add_executable(qwinsta qwinsta.c qwinsta.rc)
set_module_type(qwinsta win32cui UNICODE)
target_link_libraries(qwinsta conutils)
add_importlibs(qwinsta wtsapi32 msvcrt kernel32)
add_cd_file(TARGET qwinsta DESTINATION reactos/system32 FOR all)
