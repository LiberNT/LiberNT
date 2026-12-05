
list(APPEND SOURCE
    WcsEnumProfiles.c
    testlist.c)

add_executable(mscms_apitest ${SOURCE})
set_module_type(mscms_apitest win32cui)
add_importlibs(mscms_apitest mscms msvcrt kernel32)
add_rostests_file(TARGET mscms_apitest)
