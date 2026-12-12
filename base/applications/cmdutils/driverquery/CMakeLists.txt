
add_executable(driverquery driverquery.c linkdate.c driverquery.rc)
set_module_type(driverquery win32cui UNICODE)
target_link_libraries(driverquery conutils)
add_importlibs(driverquery advapi32 msvcrt kernel32)
add_cd_file(TARGET driverquery DESTINATION reactos/system32 FOR all)
