
list(APPEND SOURCE
    AddressCommand.c
    Autostart.c
    DesktopShellWindow.c
    ExplorerPin.c
    DockRunningDots.c
    FilesChrome.c
    FilesDarkFrame.c
    FilesNavCutRow.c
    FilesNavLane.c
    FilesQuickAccess.c
    FilesRows.c
    FolderNavigation.c
    LaunchMonitor.c
    LiveTheme.c
    MinimizeTarget.c
    OpenFolderCalls.c
    OpenFolderHotkey.c
    QuickLinks.c
    RoundShapes.c
    RunOnce.c
    SecondaryClockPanel.c
    SecondaryTaskbarFullScreen.c
    SecondaryTaskbars.c
    SecondClick.c
    ShowDesktopHotkey.c
    StartButton.c
    StartSearchCommand.c
    TaskbarAddTab.c
    TaskPreview.c
    TaskIconScale.c
    TaskIconWait.c
    TaskbarAutoHide.c
    TaskbarGrouping.c
    TaskbarPlaces.c
    TrayChevron.c
    TrayNotify.c
    TrayPanelFullScreen.c
    UninstallLink.c
    VolumeOsd.c
    ZoomedWorkArea.c
    testlist.c)

add_executable(explorer_apitest ${SOURCE})
target_link_libraries(explorer_apitest wine uuid)
set_module_type(explorer_apitest win32cui)
add_importlibs(explorer_apitest dwmapi setupapi advapi32 cfgmgr32 ole32 oleaut32 shlwapi shell32 uxtheme user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET explorer_apitest)

add_executable(explorer_apitest_window explorer_apitest_window.c)
set_module_type(explorer_apitest_window win32gui UNICODE)
add_importlibs(explorer_apitest_window user32 msvcrt kernel32)
add_rostests_file(TARGET explorer_apitest_window)
add_dependencies(explorer_apitest explorer_apitest_window)

spec2def(buttonmenu_module.dll buttonmenu_module.spec)

add_library(buttonmenu_module MODULE ButtonMenuModule.c ${CMAKE_CURRENT_BINARY_DIR}/buttonmenu_module.def)
set_module_type(buttonmenu_module win32dll)
add_importlibs(buttonmenu_module user32 kernel32 msvcrt)
add_rostests_file(TARGET buttonmenu_module)
add_dependencies(explorer_apitest buttonmenu_module)
