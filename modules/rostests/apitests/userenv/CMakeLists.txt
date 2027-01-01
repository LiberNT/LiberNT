
list(APPEND SOURCE
    CreateEnvironmentBlock.c
    CriticalPolicySection.c
    DeleteProfile.c
    DeleteProfileDeep.c
    GetProfileDirs.c
    LoadUserProfile.c
    Ordinals.c
    ProfileCreation.c
    SystemProfileLocalLow.c
    UserPath.c
    testlist.c)

add_executable(userenv_apitest ${SOURCE})
target_link_libraries(userenv_apitest wine ${PSEH_LIB})
set_module_type(userenv_apitest win32cui)
add_importlibs(userenv_apitest userenv advapi32 netapi32 msvcrt kernel32)
add_rostests_file(TARGET userenv_apitest)
