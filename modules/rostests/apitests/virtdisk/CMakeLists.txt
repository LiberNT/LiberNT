
list(APPEND SOURCE
    Iso.c
    ShellMount.c
    VolumeBroadcast.c
    testlist.c)

add_executable(virtdisk_apitest ${SOURCE})
target_link_libraries(virtdisk_apitest wine)
set_module_type(virtdisk_apitest win32cui)
add_importlibs(virtdisk_apitest virtdisk shell32 shlwapi user32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET virtdisk_apitest)
