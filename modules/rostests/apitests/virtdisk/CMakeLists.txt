
list(APPEND SOURCE
    IsoMount.c
    IsoScsi.c
    NtfsLogMount.c
    TxfReplayMount.c
    ShellMount.c
    StorageDependency.c
    VhdMount.c
    VhdSecurity.c
    UdfMount.c
    VirtDiskApi.c
    testlist.c)

add_executable(virtdisk_apitest ${SOURCE})
target_link_libraries(virtdisk_apitest wine uuid volresize)
set_module_type(virtdisk_apitest win32cui)
add_importlibs(virtdisk_apitest setupapi advapi32 shell32 ole32 oleaut32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET virtdisk_apitest)
