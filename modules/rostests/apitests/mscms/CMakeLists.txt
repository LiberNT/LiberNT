
list(APPEND SOURCE
    DisplayProfile.c
    InstallProfileName.c
    PerUserProfiles.c
    ProfileSize.c
    WcsEnumProfiles.c
    testlist.c)

add_executable(mscms_apitest ${SOURCE})
set_module_type(mscms_apitest win32cui)
add_importlibs(mscms_apitest mscms user32 msvcrt kernel32)
add_rostests_file(TARGET mscms_apitest)
