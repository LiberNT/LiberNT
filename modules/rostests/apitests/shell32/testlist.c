
#define STANDALONE
#include <wine/test.h>

extern void func_WindowPropertyStore(void);
extern void func_AddCommas(void);
extern void func_AssocCreateElement(void);
extern void func_AssocCreateForClasses(void);
extern void func_DefaultProperties(void);
extern void func_DriveRemovedNotify(void);
extern void func_ILLoadFromStreamEx(void);
extern void func_ItemPropertyStores(void);
extern void func_KnownFolderThreading(void);
extern void func_KnownFolderName(void);
extern void func_KnownFolderX64(void);
extern void func_LocalizedName(void);
extern void func_AssocFileMenu(void);
extern void func_AssocUserChoice(void);
extern void func_SHAssocEnumHandlers(void);
extern void func_SHGetDriveMedia(void);
extern void func_DriveBackupAvailability(void);
extern void func_StockIconResources(void);
extern void func_Control_RunDLLW(void);
extern void func_CFSFolder(void);
extern void func_DesktopPropertiesMnemonic(void);
extern void func_CheckEscapes(void);
extern void func_CIDLData(void);
extern void func_CMyComputer(void);
extern void func_CopyMoveToDialog(void);
extern void func_CopyMoveToMenu(void);
extern void func_DriveDesktopShortcut(void);
extern void func_DesktopThisPCFind(void);
extern void func_ClassRegistryLimits(void);
extern void func_CommandLineToArgvW(void);
extern void func_CommandTemplate(void);
extern void func_ControlPanelItem(void);
extern void func_CShellDesktop(void);
extern void func_DesktopWallpaper(void);
extern void func_CascadeVerbs(void);
extern void func_DefaultContextMenu(void);
extern void func_DesktopBackgroundMenu(void);
extern void func_NewMenuRegistration(void);
extern void func_BackgroundStaticVerb(void);
extern void func_ShellExtensionNames(void);
extern void func_DesktopHideThisPC(void);
extern void func_DesktopHideNetwork(void);
extern void func_DesktopHideUsersFiles(void);
extern void func_DesktopHideControlPanel(void);
extern void func_DesktopNamespaceMenu(void);
extern void func_DefaultDeleteCallback(void);
extern void func_QueuedCopyConflicts(void);
extern void func_DesktopRenameMnemonic(void);
extern void func_FileContextMenuMnemonics(void);
extern void func_DirectoryContextMenuMnemonics(void);
extern void func_DesktopProperties(void);
extern void func_DesktopRename(void);
extern void func_DesktopFolderNotifications(void);
extern void func_CShellDispatch(void);
extern void func_DesktopLink(void);
extern void func_CShellLink(void);
extern void func_CShellLinkExecuteClass(void);
extern void func_CShellLinkExecuteProcessHandle(void);
extern void func_CUserNotification(void);
extern void func_DragDrop(void);
extern void func_DragDropAlt(void);
extern void func_DriveOptimizeAvailability(void);
extern void func_ExplorerCommandVerb(void);
extern void func_ExtractIconEx(void);
extern void func_FileSystemFolder(void);
extern void func_FileTypeName(void);
extern void func_GenericFileTypeName(void);
extern void func_FindExecutable(void);
extern void func_FolderItemsEnum(void);
extern void func_FolderReuseObserver(void);
extern void func_FolderOptionsControlPanel(void);
extern void func_GetDisplayNameOf(void);
extern void func_GUIDFromString(void);
extern void func_DesktopIconPlaces(void);
extern void func_IconPositions(void);
extern void func_ExplorerLabelLanguage(void);
extern void func_FolderTileModes(void);
extern void func_FolderVisualProperties(void);
extern void func_ComputerFirstPaint(void);
extern void func_ExplorerBrowserColumns(void);
extern void func_FolderViewSizeIsolation(void);
extern void func_ShellImageListInitialization(void);
extern void func_ImageAssociations(void);
extern void func_ILCreateFromPath(void);
extern void func_ILIsEqual(void);
extern void func_Int64ToString(void);
extern void func_ItemIDListLongName(void);
extern void func_FolderViewClosing(void);
extern void func_FolderViewDriveNotifications(void);
extern void func_FolderViewDuplicateItems(void);
extern void func_FolderViewEmptyMessage(void);
extern void func_FolderViewIconLoading(void);
extern void func_FolderViewResize(void);
extern void func_FolderViewSelectItem(void);
extern void func_IShellFolderViewCB(void);
extern void func_LockServer(void);
extern void func_NamespaceTreeNotify(void);
extern void func_DesktopNetworkFind(void);
extern void func_menu(void);
extern void func_MenuBandEmptyFolder(void);
extern void func_MenuBandKey(void);
extern void func_MenuBandRules(void);
extern void func_MenuBandSite(void);
extern void func_MenuInput(void);
extern void func_MenuMouse(void);
extern void func_MenuPopupBar(void);
extern void func_MergedFolder(void);
extern void func_MenuBandLook(void);
extern void func_MenuBandMenus(void);
extern void func_MenuBandSystem(void);
extern void func_OpenAs_RunDLL(void);
extern void func_PathIsEqualOrSubFolder(void);
extern void func_PathIsSlow(void);
extern void func_RecycleBin(void);
extern void func_PathIsTemporary(void);
extern void func_PathMakeUniqueName(void);
extern void func_PathProcessCommand(void);
extern void func_PathResolve(void);
extern void func_ProgramFilesDir(void);
extern void func_SHGetFolderPathToken(void);
extern void func_SHSetFolderPath(void);
extern void func_PIDL(void);
extern void func_RealShellExecuteEx(void);
extern void func_ScriptFiles(void);
extern void func_RegItemDisplayName(void);
extern void func_RegItemParse(void);
extern void func_SHAppBarMessage(void);
extern void func_SHChangeNotify(void);
extern void func_SHChangeNotifyLocalized(void);
extern void func_SHChangeNotifyBroker(void);
extern void func_SHChangeNotifyReject(void);
extern void func_SHChangeNotifyShortPath(void);
extern void func_SHChangeNotifyWatch(void);
extern void func_SHCoCreateInstance(void);
extern void func_SHCreateDataObject(void);
extern void func_SHCreateFileDataObject(void);
extern void func_SHCreateFileExtractIconW(void);
extern void func_SHDefExtractIcon(void);
extern void func_SHEnumerateUnreadMailAccountsW(void);
extern void func_SHEvaluateSystemCommandTemplate(void);
extern void func_She(void);
extern void func_ShellApplicationScript(void);
extern void func_ShellExec_RunDLL(void);
extern void func_ShellExecCmdLine(void);
extern void func_ShellExecuteEx(void);
extern void func_ShellExecuteSlash(void);
extern void func_TimeDateApplet(void);
extern void func_ShellExecuteLink(void);
extern void func_ShellExecuteRules(void);
extern void func_ShellExecuteUrlExe(void);
extern void func_ShellExecuteW(void);
extern void func_ShellHook(void);
extern void func_Shell_NotifyIconGetRect(void);
extern void func_Shell_NotifyIconGetRectOverflow(void);
extern void func_ShellState(void);
extern void func_ShellStateDefaults(void);
extern void func_SHGetAttributesFromDataObject(void);
extern void func_SHFileOperationRename(void);
extern void func_SHOpenFolderAndSelectItems(void);
extern void func_SHGetComputerDisplayNameW(void);
extern void func_SHGetFileInfo(void);
extern void func_DesktopShortcutCaption(void);
extern void func_ShellLinkArguments(void);
extern void func_ShellLinkCallers(void);
extern void func_ShellLinkFile(void);
extern void func_ShellNotifyIconData(void);
extern void func_SHGetUnreadMailCountW(void);
extern void func_SHGetUserDisplayName(void);
extern void func_SHIsBadInterfacePtr(void);
extern void func_SHLimitInputEdit(void);
extern void func_SHParseDisplayName(void);
extern void func_ShortcutNames(void);
extern void func_FolderOpenNewWindow(void);
extern void func_FolderOpenNewWindowHosts(void);
extern void func_SHShouldShowWizards(void);
extern void func_SHSimpleIDListFromPath(void);
extern void func_SHRestricted(void);
extern void func_SHSetUnreadMailCountW(void);
extern void func_StrRStr(void);
extern void func_UsersFilesFolder(void);
extern void func_DesktopRenameAvailability(void);
extern void func_StartButtonExplorerMenu(void);
extern void func_ShellMergeMenusBitmap(void);
extern void func_StaticVerbIcon(void);
extern void func_StartMenuPin(void);

extern void func_Win81Ordinals(void);

extern void func_LargeFileSize(void);
extern void func_ProgressDialog(void);
extern void func_DeleteLongPath(void);
extern void func_ModernShell(void);
extern void func_Thumbnails(void);
extern void func_ShellItemProperties(void);
extern void func_ShellItemZone(void);
extern void func_SearchFolder(void);
extern void func_RecentDocs(void);
extern void func_RunFileDlg(void);
extern void func_RunFileDlgHistory(void);
extern void func_PreviewHandler(void);
extern void func_RunFileDlgDirectory(void);
extern void func_QuickAccessPin(void);
extern void func_QuickAccessPins(void);
extern void func_RunFileDlgHistorySpaces(void);

const struct test winetest_testlist[] =
{
    { "LargeFileSize", func_LargeFileSize },
    { "ProgressDialog", func_ProgressDialog },
    { "DeleteLongPath", func_DeleteLongPath },
    { "ModernShell", func_ModernShell },
    { "Thumbnails", func_Thumbnails },
    { "ShellItemProperties", func_ShellItemProperties },
    { "ShellItemZone", func_ShellItemZone },
    { "SearchFolder", func_SearchFolder },
    { "RecentDocs", func_RecentDocs },
    { "RunFileDlg", func_RunFileDlg },
    { "RunFileDlgHistory", func_RunFileDlgHistory },
    { "PreviewHandler", func_PreviewHandler },
    { "RunFileDlgDirectory", func_RunFileDlgDirectory },
    { "QuickAccessPin", func_QuickAccessPin },
    { "QuickAccessPins", func_QuickAccessPins },
    { "WindowPropertyStore", func_WindowPropertyStore },
    { "StartButtonExplorerMenu", func_StartButtonExplorerMenu },
    { "ShellMergeMenusBitmap", func_ShellMergeMenusBitmap },
    { "StaticVerbIcon", func_StaticVerbIcon },
    { "StartMenuPin", func_StartMenuPin },
    { "AddCommas", func_AddCommas },
    { "AssocCreateElement", func_AssocCreateElement },
    { "AssocCreateForClasses", func_AssocCreateForClasses },
    { "DefaultProperties", func_DefaultProperties },
    { "DriveRemovedNotify", func_DriveRemovedNotify },
    { "ILLoadFromStreamEx", func_ILLoadFromStreamEx },
    { "ItemPropertyStores", func_ItemPropertyStores },
    { "KnownFolderThreading", func_KnownFolderThreading },
    { "KnownFolderName", func_KnownFolderName },
    { "KnownFolderX64", func_KnownFolderX64 },
    { "LocalizedName", func_LocalizedName },
    { "AssocFileMenu", func_AssocFileMenu },
    { "AssocUserChoice", func_AssocUserChoice },
    { "SHAssocEnumHandlers", func_SHAssocEnumHandlers },
    { "SHGetDriveMedia", func_SHGetDriveMedia },
    { "DriveBackupAvailability", func_DriveBackupAvailability },
    { "StockIconResources", func_StockIconResources },
    { "Control_RunDLLW", func_Control_RunDLLW },
    { "CFSFolder", func_CFSFolder },
    { "DesktopPropertiesMnemonic", func_DesktopPropertiesMnemonic },
    { "CheckEscapes", func_CheckEscapes },
    { "CIDLData", func_CIDLData },
    { "CMyComputer", func_CMyComputer },
    { "CopyMoveToDialog", func_CopyMoveToDialog },
    { "CopyMoveToMenu", func_CopyMoveToMenu },
    { "DriveDesktopShortcut", func_DriveDesktopShortcut },
    { "DesktopThisPCFind", func_DesktopThisPCFind },
    { "ClassRegistryLimits", func_ClassRegistryLimits },
    { "CommandLineToArgvW", func_CommandLineToArgvW },
    { "CommandTemplate", func_CommandTemplate },
    { "ControlPanelItem", func_ControlPanelItem },
    { "CShellDesktop", func_CShellDesktop },
    { "DesktopWallpaper", func_DesktopWallpaper },
    { "CascadeVerbs", func_CascadeVerbs },
    { "DefaultContextMenu", func_DefaultContextMenu },
    { "DesktopBackgroundMenu", func_DesktopBackgroundMenu },
    { "NewMenuRegistration", func_NewMenuRegistration },
    { "BackgroundStaticVerb", func_BackgroundStaticVerb },
    { "ShellExtensionNames", func_ShellExtensionNames },
    { "DesktopHideThisPC", func_DesktopHideThisPC },
    { "DesktopHideNetwork", func_DesktopHideNetwork },
    { "DesktopHideUsersFiles", func_DesktopHideUsersFiles },
    { "DesktopHideControlPanel", func_DesktopHideControlPanel },
    { "DesktopNamespaceMenu", func_DesktopNamespaceMenu },
    { "DefaultDeleteCallback", func_DefaultDeleteCallback },
    { "QueuedCopyConflicts", func_QueuedCopyConflicts },
    { "DesktopRenameMnemonic", func_DesktopRenameMnemonic },
    { "FileContextMenuMnemonics", func_FileContextMenuMnemonics },
    { "DirectoryContextMenuMnemonics", func_DirectoryContextMenuMnemonics },
    { "DesktopProperties", func_DesktopProperties },
    { "DesktopRename", func_DesktopRename },
    { "DesktopFolderNotifications", func_DesktopFolderNotifications },
    { "CShellDispatch", func_CShellDispatch },
    { "DesktopLink", func_DesktopLink },
    { "CShellLink", func_CShellLink },
    { "CShellLinkExecuteClass", func_CShellLinkExecuteClass },
    { "CShellLinkExecuteProcessHandle", func_CShellLinkExecuteProcessHandle },
    //{ "CUserNotification", func_CUserNotification }, // Test is broken on Win 2003
    { "DragDrop", func_DragDrop },
    { "DragDropAlt", func_DragDropAlt },
    { "DriveOptimizeAvailability", func_DriveOptimizeAvailability },
    { "ExplorerCommandVerb", func_ExplorerCommandVerb },
    { "ExtractIconEx", func_ExtractIconEx },
    { "FileSystemFolder", func_FileSystemFolder },
    { "FileTypeName", func_FileTypeName },
    { "GenericFileTypeName", func_GenericFileTypeName },
    { "FindExecutable", func_FindExecutable },
    { "FolderItemsEnum", func_FolderItemsEnum },
    { "FolderReuseObserver", func_FolderReuseObserver },
    { "FolderOptionsControlPanel", func_FolderOptionsControlPanel },
    { "GetDisplayNameOf", func_GetDisplayNameOf },
    { "GUIDFromString", func_GUIDFromString },
    { "DesktopIconPlaces", func_DesktopIconPlaces },
    { "IconPositions", func_IconPositions },
    { "ExplorerLabelLanguage", func_ExplorerLabelLanguage },
    { "FolderTileModes", func_FolderTileModes },
    { "FolderVisualProperties", func_FolderVisualProperties },
    { "ComputerFirstPaint", func_ComputerFirstPaint },
    { "ExplorerBrowserColumns", func_ExplorerBrowserColumns },
    { "FolderViewSizeIsolation", func_FolderViewSizeIsolation },
    { "ShellImageListInitialization", func_ShellImageListInitialization },
    { "ImageAssociations", func_ImageAssociations },
    { "ILCreateFromPath", func_ILCreateFromPath },
    { "ILIsEqual", func_ILIsEqual },
    { "Int64ToString", func_Int64ToString },
    { "ItemIDListLongName", func_ItemIDListLongName },
    { "FolderViewClosing", func_FolderViewClosing },
    { "FolderViewDriveNotifications", func_FolderViewDriveNotifications },
    { "FolderViewDuplicateItems", func_FolderViewDuplicateItems },
    { "FolderViewEmptyMessage", func_FolderViewEmptyMessage },
    { "FolderViewIconLoading", func_FolderViewIconLoading },
    { "FolderViewResize", func_FolderViewResize },
    { "FolderViewSelectItem", func_FolderViewSelectItem },
    { "IShellFolderViewCB", func_IShellFolderViewCB },
    { "NamespaceTreeNotify", func_NamespaceTreeNotify },
    { "LockServer", func_LockServer },
    { "DesktopNetworkFind", func_DesktopNetworkFind },
    { "menu", func_menu },
    { "MenuBandEmptyFolder", func_MenuBandEmptyFolder },
    { "MenuBandKey", func_MenuBandKey },
    { "MenuBandRules", func_MenuBandRules },
    { "MenuBandSite", func_MenuBandSite },
    { "MenuInput", func_MenuInput },
    { "MenuMouse", func_MenuMouse },
    { "MenuPopupBar", func_MenuPopupBar },
    { "MergedFolder", func_MergedFolder },
    { "MenuBandLook", func_MenuBandLook },
    { "MenuBandMenus", func_MenuBandMenus },
    { "MenuBandSystem", func_MenuBandSystem },
    //{ "OpenAs_RunDLL", func_OpenAs_RunDLL }, // Test hangs on Win 2003
    { "PathIsEqualOrSubFolder", func_PathIsEqualOrSubFolder },
    { "PathIsSlow", func_PathIsSlow },
    { "RecycleBin", func_RecycleBin },
    { "PathIsTemporary", func_PathIsTemporary },
    { "PathMakeUniqueName", func_PathMakeUniqueName },
    { "PathProcessCommand", func_PathProcessCommand },
    { "PathResolve", func_PathResolve },
    { "ProgramFilesDir", func_ProgramFilesDir },
    { "SHGetFolderPathToken", func_SHGetFolderPathToken },
    { "SHSetFolderPath", func_SHSetFolderPath },
    { "PIDL", func_PIDL },
    { "RealShellExecuteEx", func_RealShellExecuteEx },
    { "ScriptFiles", func_ScriptFiles },
    { "RegItemDisplayName", func_RegItemDisplayName },
    { "RegItemParse", func_RegItemParse },
    { "SHAppBarMessage", func_SHAppBarMessage },
    { "SHChangeNotify", func_SHChangeNotify },
    { "SHChangeNotifyLocalized", func_SHChangeNotifyLocalized },
    { "SHChangeNotifyBroker", func_SHChangeNotifyBroker },
    { "SHChangeNotifyReject", func_SHChangeNotifyReject },
    { "SHChangeNotifyShortPath", func_SHChangeNotifyShortPath },
    { "SHChangeNotifyWatch", func_SHChangeNotifyWatch },
    { "SHCoCreateInstance", func_SHCoCreateInstance },
    { "SHCreateDataObject", func_SHCreateDataObject },
    { "SHCreateFileDataObject", func_SHCreateFileDataObject },
    { "SHCreateFileExtractIconW", func_SHCreateFileExtractIconW },
    { "SHDefExtractIcon", func_SHDefExtractIcon },
    { "SHEnumerateUnreadMailAccountsW", func_SHEnumerateUnreadMailAccountsW },
    { "SHEvaluateSystemCommandTemplate", func_SHEvaluateSystemCommandTemplate },
    { "She", func_She },
    { "ShellApplicationScript", func_ShellApplicationScript },
    //{ "ShellExec_RunDLL", func_ShellExec_RunDLL }, Broke on Windows
    //{ "ShellExecCmdLine", func_ShellExecCmdLine }, Broke on Windows
    { "ShellExecuteEx", func_ShellExecuteEx }, // Mostly broken on Windows, only simple tests enabled
    { "ShellExecuteSlash", func_ShellExecuteSlash },
    { "TimeDateApplet", func_TimeDateApplet },
    { "ShellExecuteLink", func_ShellExecuteLink },
    { "ShellExecuteRules", func_ShellExecuteRules },
    { "ShellExecuteUrlExe", func_ShellExecuteUrlExe },
    //{ "ShellExecuteW", func_ShellExecuteW }, Broke on Windows
    { "ShellHook", func_ShellHook },
    { "Shell_NotifyIconGetRect", func_Shell_NotifyIconGetRect },
    { "Shell_NotifyIconGetRectOverflow", func_Shell_NotifyIconGetRectOverflow },
    { "ShellState", func_ShellState },
    { "ShellStateDefaults", func_ShellStateDefaults },
    { "RunFileDlgHistorySpaces", func_RunFileDlgHistorySpaces },
    { "SHGetAttributesFromDataObject", func_SHGetAttributesFromDataObject },
    { "SHFileOperationRename", func_SHFileOperationRename },
    { "SHOpenFolderAndSelectItems", func_SHOpenFolderAndSelectItems },
    { "SHGetComputerDisplayNameW", func_SHGetComputerDisplayNameW },
    { "SHGetFileInfo", func_SHGetFileInfo },
    { "DesktopShortcutCaption", func_DesktopShortcutCaption },
    { "ShellLinkArguments", func_ShellLinkArguments },
    { "ShellLinkCallers", func_ShellLinkCallers },
    { "ShellLinkFile", func_ShellLinkFile },
    { "ShellNotifyIconData", func_ShellNotifyIconData },
    { "SHGetUnreadMailCountW", func_SHGetUnreadMailCountW },
    { "SHGetUserDisplayName", func_SHGetUserDisplayName },
    { "SHIsBadInterfacePtr", func_SHIsBadInterfacePtr },
    { "SHLimitInputEdit", func_SHLimitInputEdit },
    { "SHParseDisplayName", func_SHParseDisplayName },
    { "ShortcutNames", func_ShortcutNames },
    { "FolderOpenNewWindow", func_FolderOpenNewWindow },
    { "FolderOpenNewWindowHosts", func_FolderOpenNewWindowHosts },
    { "SHShouldShowWizards", func_SHShouldShowWizards },
    { "SHSimpleIDListFromPath", func_SHSimpleIDListFromPath },
    { "SHRestricted", func_SHRestricted },
    { "SHSetUnreadMailCountW", func_SHSetUnreadMailCountW },
    { "StrRStr", func_StrRStr },
    { "UsersFilesFolder", func_UsersFilesFolder },
    { "DesktopRenameAvailability", func_DesktopRenameAvailability },

    { "Win81Ordinals", func_Win81Ordinals },
    { 0, 0 }
};
