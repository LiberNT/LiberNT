
list(APPEND SOURCE
    AddressCommand.c
    Autostart.c
    BreadcrumbWait.c
    CommandLineWait.c
    DesktopShellWindow.c
    ExplorerPin.c
    DockRunningDots.c
    DriveCount.c
    DriveGoneKeys.c
    FolderRetry.c
    DriveGone.c
    FilesChrome.c
    FilesDarkFrame.c
    FilesNavCutRow.c
    FilesNavLane.c
    FilesQuickAccess.c
    FilesRows.c
    FolderNavigation.c
    GateQuit.c
    LaunchMonitor.c
    LiveTheme.c
    MinimizeTarget.c
    NetworkWait.c
    OpenFolderCalls.c
    OpenFolderHotkey.c
    PaneHandler.c
    PaneWait.c
    QuickLinks.c
    RoundShapes.c
    RunOnce.c
    SecondaryClockPanel.c
    SecondaryTaskbarFullScreen.c
    SecondaryTaskbars.c
    ShowDesktopHotkey.c
    SlowPins.c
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
    WindowTexts.c
    ZoomedWorkArea.c
    testlist.c)

add_executable(explorer_apitest ${SOURCE})
target_link_libraries(explorer_apitest wine uuid)
set_module_type(explorer_apitest win32cui)
add_importlibs(explorer_apitest dwmapi mpr setupapi advapi32 cfgmgr32 ole32 oleaut32 shlwapi shell32 uxtheme user32 gdi32 ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET explorer_apitest)

add_executable(explorer_apitest_window explorer_apitest_window.c)
set_module_type(explorer_apitest_window win32gui UNICODE)
add_importlibs(explorer_apitest_window user32 msvcrt kernel32)
add_rostests_file(TARGET explorer_apitest_window)
add_dependencies(explorer_apitest explorer_apitest_window)

spec2def(heldfolder.dll heldfolder.spec)
add_library(heldfolder MODULE heldfolder.cpp ${CMAKE_CURRENT_BINARY_DIR}/heldfolder.def)
target_link_libraries(heldfolder cppstl cpprt uuid)
set_module_type(heldfolder win32dll UNICODE)
add_importlibs(heldfolder shell32 shlwapi ole32 msvcrt kernel32)
add_rostests_file(TARGET heldfolder)
add_dependencies(explorer_apitest heldfolder)

spec2def(panehandler.dll panehandler.spec)
add_library(panehandler MODULE panehandler.cpp ${CMAKE_CURRENT_BINARY_DIR}/panehandler.def)
target_link_libraries(panehandler cppstl cpprt uuid)
set_module_type(panehandler win32dll UNICODE)
add_importlibs(panehandler shell32 shlwapi ole32 msvcrt kernel32)
add_rostests_file(TARGET panehandler)
add_dependencies(explorer_apitest panehandler)
