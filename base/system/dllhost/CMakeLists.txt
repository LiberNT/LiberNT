
add_executable(dllhost dllhost.c dllhost.rc)
set_module_type(dllhost win32gui UNICODE)
target_compile_definitions(dllhost PRIVATE CONST_VTABLE)
target_link_libraries(dllhost uuid)
add_importlibs(dllhost ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dllhost DESTINATION reactos/system32 FOR all)
