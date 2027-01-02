
add_executable(chcp codepage.c chcp.rc)
set_module_type(chcp win32cui UNICODE)
add_importlibs(chcp lntcmd msvcrt kernel32)
set_target_properties(chcp PROPERTIES SUFFIX ".com")
add_cd_file(TARGET chcp DESTINATION libernt/system32 FOR all)
