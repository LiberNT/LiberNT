
spec2def(shell32_apitest.exe shell32_apitest.spec)

list(APPEND SOURCE
    WindowPropertyStore.cpp
    AddCommas.cpp
    AssocCreateElement.cpp
    AssocCreateForClasses.cpp
    DefaultProperties.cpp
    ILLoadFromStreamEx.cpp
    ItemPropertyStores.cpp
    KnownFolderThreading.cpp
    KnownFolderName.cpp
    KnownFolderX64.cpp
    LocalizedName.cpp
    AssocUserChoice.cpp
    SHAssocEnumHandlers.cpp
    SHGetDriveMedia.cpp
    DriveBackupAvailability.cpp
    StockIconResources.c
    CFSFolder.cpp
    CheckEscapes.cpp
    CIDLData.cpp
    CMyComputer.cpp
    ClassRegistryLimits.cpp
    CommandLineToArgvW.cpp
    ControlPanelItem.cpp
    CopyMoveToMenu.cpp
    CShellDesktop.cpp
    DesktopWallpaper.cpp
    CascadeVerbs.cpp
    DefaultContextMenu.cpp
    DesktopBackgroundMenu.cpp
    CShellDispatch.cpp
    CShellLink.cpp
    ShellLinkArguments.cpp
    ShellLinkCallers.cpp
    ShellLinkFile.cpp
    ShellNotifyIconData.c
    #CUserNotification.cpp # Test is broken on Win 2003
    CommandTemplate.cpp
    Control_RunDLLW.cpp
    DragDrop.cpp
    DriveOptimizeAvailability.cpp
    DriveRemovedNotify.cpp
    ExplorerCommandVerb.cpp
    ExtractIconEx.cpp
    FileSystemFolder.cpp
    FileTypeName.cpp
    GenericFileTypeName.cpp
    FindExecutable.cpp
    FolderItemsEnum.c
    FolderReuseObserver.c
    GetDisplayNameOf.cpp
    GUIDFromString.cpp
    DesktopIconPlaces.cpp
    IconPositions.cpp
    ImageAssociations.cpp
    LockServer.cpp
    MenuBandKey.cpp
    MenuBandRules.cpp
    MenuBandSite.cpp
    MenuInput.cpp
    MenuMouse.cpp
    MenuPopupBar.cpp
    MergedFolder.cpp
    MenuBandLook.cpp
    MenuBandMenus.cpp
    MenuBandSystem.cpp
    Int64ToString.cpp
    FolderViewClosing.cpp
    FolderViewDuplicateItems.cpp
    FolderViewEmptyMessage.cpp
    FolderViewIconLoading.cpp
    FolderViewResize.cpp
    FolderViewSelectItem.cpp
    NamespaceTreeNotify.cpp
    IShellFolderViewCB.cpp
    ItemIDList.cpp
    ItemIDListLongName.cpp
    #OpenAs_RunDLL.cpp # Test hangs on Win 2003
    PathIsEqualOrSubFolder.cpp
    PathIsSlow.cpp
    PathIsTemporary.cpp
    PathMakeUniqueName.cpp
    PathProcessCommand.cpp
    PathResolve.cpp
    PreviewHandler.cpp
    ProgramFilesDir.cpp
    QuickAccessPin.cpp
    QuickAccessPins.cpp
    SHGetFolderPathToken.cpp
    SHSetFolderPath.cpp
    RealShellExecuteEx.cpp
    ScriptFiles.c
    RecycleBin.cpp
    RecentDocs.cpp
    RunFileDlg.cpp
    RunFileDlgDirectory.cpp
    RegItemDisplayName.cpp
    RegItemParse.cpp
    SearchFolder.cpp
    SHAppBarMessage.cpp
    SHChangeNotify.cpp
    SHChangeNotifyLocalized.cpp
    SHChangeNotifyWatch.cpp
    SHCoCreateInstance.cpp
    SHCreateDataObject.cpp
    SHCreateFileDataObject.cpp
    SHCreateFileExtractIconW.cpp
    SHEvaluateSystemCommandTemplate.cpp
    SHGetComputerDisplayNameW.cpp
    SHGetUnreadMailCountW.cpp
    SHIsBadInterfacePtr.cpp
    SHParseDisplayName.cpp
    ShortcutNames.cpp
    SHRestricted.cpp
    SHShouldShowWizards.cpp
    SHEnumerateUnreadMailAccountsW.cpp
    She.cpp
    #ShellExec_RunDLL.cpp # Broke on Windows
    #ShellExecCmdLine.cpp # Broke on Windows
    ShellExecuteEx.cpp
    ShellExecuteSlash.cpp
    TimeDateApplet.c
    ShellExecuteLink.cpp
    ShellExecuteRules.cpp
    ShellApplicationScript.cpp
    ShellExtensionNames.cpp
    ShellExecuteUrlExe.cpp
    #ShellExecuteW.cpp # Broke on Windows
    ShellHook.cpp
    ShellInfo.cpp
    ShellItemProperties.cpp
    ShellItemZone.cpp
    Shell_NotifyIconGetRect.cpp
    ShellState.cpp
    ShellStateDefaults.cpp
    SHGetAttributesFromDataObject.cpp
    SHGetUserDisplayName.cpp
    SHLimitInputEdit.cpp
    SHFileOperationRename.cpp
    SHOpenFolderAndSelectItems.cpp
    SHSetUnreadMailCountW.cpp
    StrRStr.cpp
    Thumbnails.cpp
    UsersFilesFolder.cpp
    menu.cpp
    shelltest.cpp)

list(APPEND PCH_SKIP_SOURCE
    LargeFileSize.c
    DeleteLongPath.c
    ProgressDialog.c
    ModernShell.c
    StartMenuPin.c
    Win81Ordinals.c
    testlist.c)

add_executable(shell32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    resource.rc
    ${CMAKE_CURRENT_BINARY_DIR}/shell32_apitest.def)

set_target_properties(shell32_apitest
    PROPERTIES
    ENABLE_EXPORTS TRUE
    DEFINE_SYMBOL "")

target_link_libraries(shell32_apitest wine uuid ${PSEH_LIB} cpprt atl_classes)
set_module_type(shell32_apitest win32cui)
target_compile_definitions(shell32_apitest PRIVATE UNICODE _UNICODE)
add_importlibs(shell32_apitest user32 gdi32 shell32 shlwapi ole32 oleaut32 advapi32 shlwapi comctl32 propsys cfgmgr32 msvcrt kernel32 ntdll)
add_pch(shell32_apitest shelltest.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET shell32_apitest)

# shell32_apitest_sub.exe
add_executable(shell32_apitest_sub shell32_apitest_sub.cpp)
target_link_libraries(shell32_apitest_sub cpprt atl_classes)
set_module_type(shell32_apitest_sub win32gui UNICODE)
add_importlibs(shell32_apitest_sub msvcrt kernel32 user32 shell32 shlwapi ole32)
add_rostests_file(TARGET shell32_apitest_sub SUBDIR testdata)
add_dependencies(shell32_apitest shell32_apitest_sub)

add_executable(run_history_helper RunHistoryHelper.c)
set_module_type(run_history_helper win32cui UNICODE)
add_importlibs(run_history_helper msvcrt kernel32)
add_rostests_file(TARGET run_history_helper SUBDIR testdata)
add_dependencies(shell32_apitest run_history_helper)

add_executable(folder_execute_helper FolderExecuteHelper.c)
set_module_type(folder_execute_helper win32cui UNICODE)
add_importlibs(folder_execute_helper msvcrt kernel32)
add_rostests_file(TARGET folder_execute_helper SUBDIR testdata)
add_dependencies(shell32_apitest folder_execute_helper)

add_executable(folder_execute_apitest FolderExecute.cpp FolderExecuteTestlist.c)
target_compile_definitions(folder_execute_apitest PRIVATE HAVE_APITEST UNICODE _UNICODE)
target_link_libraries(folder_execute_apitest wine uuid cpprt atl_classes)
set_module_type(folder_execute_apitest win32cui)
add_importlibs(folder_execute_apitest shell32 shlwapi ole32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET folder_execute_apitest)
add_dependencies(folder_execute_apitest folder_execute_helper)
