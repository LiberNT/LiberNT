
list(APPEND SOURCE
    AddressCommand.c
    FolderNavigation.c
    SecondaryTaskbars.c
    StartButton.c
    StartSearchCommand.c
    StartMenuSearchAsync.cpp
    StartMenuSearchQuality.cpp
    ../../../../base/shell/explorer/startmnusearch.cpp
    TaskbarGrouping.c
    VolumeOsd.c
    testlist.c)

add_executable(explorer_apitest ${SOURCE})
target_link_libraries(explorer_apitest wine cpprt uuid)
set_module_type(explorer_apitest win32cui)
add_importlibs(explorer_apitest advapi32 ole32 shell32 shlwapi uxtheme user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET explorer_apitest)
