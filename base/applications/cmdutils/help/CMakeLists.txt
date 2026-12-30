
add_executable(cmd_help topics.c help.rc)
set_module_type(cmd_help win32cui UNICODE)
add_importlibs(cmd_help lntcmd user32 msvcrt kernel32)
set_target_properties(cmd_help PROPERTIES OUTPUT_NAME "help")
add_cd_file(TARGET cmd_help DESTINATION libernt/system32 FOR all)
