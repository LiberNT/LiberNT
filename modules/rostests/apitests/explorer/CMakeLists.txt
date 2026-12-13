
list(APPEND SOURCE
    AddressCommand.c
    ExplorerPin.c
    DockRunningDots.c
    FilesChrome.c
    FilesNavLane.c
    FilesRows.c
    FolderNavigation.c
    LiveTheme.c
    MinimizeTarget.c
    OpenFolderCalls.c
    OpenFolderHotkey.c
    RoundShapes.c
    RunOnce.c
    SecondaryClockPanel.c
    SecondaryTaskbars.c
    ShowDesktopHotkey.c
    StartButton.c
    StartSearchCommand.c
    TaskPreview.c
    TaskIconScale.c
    TaskIconWait.c
    TaskbarGrouping.c
    TaskbarPlaces.c
    TrayChevron.c
    TrayPanelFullScreen.c
    VolumeOsd.c
    ZoomedWorkArea.c
    testlist.c)

add_executable(explorer_apitest ${SOURCE})
target_link_libraries(explorer_apitest wine uuid)
set_module_type(explorer_apitest win32cui)
add_importlibs(explorer_apitest advapi32 ole32 shlwapi shell32 uxtheme user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET explorer_apitest)
