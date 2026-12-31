#define STANDALONE
#include <apitest.h>

extern void func_SlowPins(void);
extern void func_DriveGoneKeys(void);
extern void func_FolderRetry(void);
extern void func_DriveCount(void);
extern void func_DriveGone(void);
extern void func_AddressCommand(void);
extern void func_AutostartUser(void);
extern void func_BreadcrumbWait(void);
extern void func_CommandLineWait(void);
extern void func_DesktopShellExit(void);
extern void func_DesktopShellWindow(void);
extern void func_ExplorerPin(void);
extern void func_DisplayChangeInDisplayChange(void);
extern void func_FilesChrome(void);
extern void func_FilesClassicChrome(void);
extern void func_FilesDefaultChrome(void);
extern void func_FilesCommands(void);
extern void func_FilesComputer(void);
extern void func_FilesDarkFrame(void);
extern void func_FilesRows(void);
extern void func_FilesFirstOpen(void);
extern void func_FilesNavigationScroll(void);
extern void func_FilesNavCutRow(void);
extern void func_FilesNavLane(void);
extern void func_FilesNavButtons(void);
extern void func_FilesNavDriveRemoved(void);
extern void func_FilesNavDriveReplaced(void);
extern void func_FilesNavDriveExpanded(void);
extern void func_FilesQuickAccessPane(void);
extern void func_FilesNavPins(void);
extern void func_FilesSavedColumns(void);
extern void func_FilesComputerLayout(void);
extern void func_FilesEmptyLayout(void);
extern void func_FilesGrid(void);
extern void func_FilesGlassText(void);
extern void func_FilesSelectionBreeze(void);
extern void func_FilesSelectionLiberNT(void);
extern void func_FilesSelectionOxygen(void);
extern void func_EarzuListHeader(void);
extern void func_FilesNavSelection(void);
extern void func_FilesNavigation(void);
extern void func_FolderIcons(void);
extern void func_FolderNavigation(void);
extern void func_MinimizeTarget(void);
extern void func_NetworkWait(void);
extern void func_PaneHandler(void);
extern void func_PaneWait(void);
extern void func_OpenFolderCalls(void);
extern void func_OpenFolderHotkey(void);
extern void func_GateQuit(void);
extern void func_LaunchMonitor(void);
extern void func_LiveTheme(void);
extern void func_QuickLinks(void);
extern void func_RoundShapes(void);
extern void func_RunOnceCommand(void);
extern void func_RunOnceEntries(void);
extern void func_RunOnceLogon(void);
extern void func_RunOnceSetup(void);
extern void func_SecondaryClockPanel(void);
extern void func_SecondaryTaskbarFullScreen(void);
extern void func_SecondaryTaskbarStays(void);
extern void func_SecondaryTaskbars(void);
extern void func_ShowDesktopHotkey(void);
extern void func_StartButton(void);
extern void func_StartLogo(void);
extern void func_StartOnSecondaryTaskbar(void);
extern void func_StartSearchCommand(void);
extern void func_StartSearchField(void);
extern void func_StartSearchPrefix(void);
extern void func_StartUninstall(void);
extern void func_DockRunningDots(void);
extern void func_TaskPreview(void);
extern void func_TaskbarAddTab(void);
extern void func_TaskIconScale(void);
extern void func_TaskIconWait(void);
extern void func_TaskbarAutoHide(void);
extern void func_TaskbarGrouping(void);
extern void func_TaskbarPlaces(void);
extern void func_SecondaryTaskbarFollows(void);
extern void func_TrayChevronRestart(void);
extern void func_TrayNotifyRegistry(void);
extern void func_TrayContextMenu(void);
extern void func_TrayPanelFullScreen(void);
extern void func_TraySizing(void);
extern void func_UninstallMatch(void);
extern void func_VolumeOsd(void);
extern void func_WindowTexts(void);
extern void func_ZoomedWorkArea(void);

const struct test winetest_testlist[] =
{
    { "SlowPins", func_SlowPins },
    { "DriveGoneKeys", func_DriveGoneKeys },
    { "FolderRetry", func_FolderRetry },
    { "DriveCount", func_DriveCount },
    { "DriveGone", func_DriveGone },
    { "AddressCommand", func_AddressCommand },
    { "BreadcrumbWait", func_BreadcrumbWait },
    { "CommandLineWait", func_CommandLineWait },
    { "DesktopShellExit", func_DesktopShellExit },
    { "DesktopShellWindow", func_DesktopShellWindow },
    { "ExplorerPin", func_ExplorerPin },
    { "DisplayChangeInDisplayChange", func_DisplayChangeInDisplayChange },
    { "FilesChrome", func_FilesChrome },
    { "FilesClassicChrome", func_FilesClassicChrome },
    { "FilesDefaultChrome", func_FilesDefaultChrome },
    { "FilesCommands", func_FilesCommands },
    { "FilesComputer", func_FilesComputer },
    { "FilesDarkFrame", func_FilesDarkFrame },
    { "FilesRows", func_FilesRows },
    { "FilesFirstOpen", func_FilesFirstOpen },
    { "FilesNavigationScroll", func_FilesNavigationScroll },
    { "FilesNavCutRow", func_FilesNavCutRow },
    { "FilesNavLane", func_FilesNavLane },
    { "FilesNavButtons", func_FilesNavButtons },
    { "FilesNavDriveRemoved", func_FilesNavDriveRemoved },
    { "FilesNavDriveReplaced", func_FilesNavDriveReplaced },
    { "FilesNavDriveExpanded", func_FilesNavDriveExpanded },
    { "FilesQuickAccessPane", func_FilesQuickAccessPane },
    { "FilesNavPins", func_FilesNavPins },
    { "FilesSavedColumns", func_FilesSavedColumns },
    { "FilesComputerLayout", func_FilesComputerLayout },
    { "FilesEmptyLayout", func_FilesEmptyLayout },
    { "FilesGrid", func_FilesGrid },
    { "FilesGlassText", func_FilesGlassText },
    { "FilesSelectionBreeze", func_FilesSelectionBreeze },
    { "FilesSelectionLiberNT", func_FilesSelectionLiberNT },
    { "FilesSelectionOxygen", func_FilesSelectionOxygen },
    { "EarzuListHeader", func_EarzuListHeader },
    { "FilesNavSelection", func_FilesNavSelection },
    { "FilesNavigation", func_FilesNavigation },
    { "FolderIcons", func_FolderIcons },
    { "FolderNavigation", func_FolderNavigation },
    { "MinimizeTarget", func_MinimizeTarget },
    { "NetworkWait", func_NetworkWait },
    { "PaneHandler", func_PaneHandler },
    { "PaneWait", func_PaneWait },
    { "OpenFolderCalls", func_OpenFolderCalls },
    { "OpenFolderHotkey", func_OpenFolderHotkey },
    { "GateQuit", func_GateQuit },
    { "LaunchMonitor", func_LaunchMonitor },
    { "LiveTheme", func_LiveTheme },
    { "QuickLinks", func_QuickLinks },
    { "RoundShapes", func_RoundShapes },
    { "RunOnceCommand", func_RunOnceCommand },
    { "RunOnceEntries", func_RunOnceEntries },
    { "RunOnceLogon", func_RunOnceLogon },
    { "RunOnceSetup", func_RunOnceSetup },
    { "SecondaryClockPanel", func_SecondaryClockPanel },
    { "SecondaryTaskbarFullScreen", func_SecondaryTaskbarFullScreen },
    { "SecondaryTaskbarStays", func_SecondaryTaskbarStays },
    { "SecondaryTaskbars", func_SecondaryTaskbars },
    { "ShowDesktopHotkey", func_ShowDesktopHotkey },
    { "StartButton", func_StartButton },
    { "StartLogo", func_StartLogo },
    { "StartOnSecondaryTaskbar", func_StartOnSecondaryTaskbar },
    { "StartSearchCommand", func_StartSearchCommand },
    { "StartSearchField", func_StartSearchField },
    { "StartSearchPrefix", func_StartSearchPrefix },
    { "StartUninstall", func_StartUninstall },
    { "DockRunningDots", func_DockRunningDots },
    { "TaskPreview", func_TaskPreview },
    { "TaskbarAddTab", func_TaskbarAddTab },
    { "TaskIconScale", func_TaskIconScale },
    { "TaskIconWait", func_TaskIconWait },
    { "TaskbarAutoHide", func_TaskbarAutoHide },
    { "TaskbarGrouping", func_TaskbarGrouping },
    { "TaskbarPlaces", func_TaskbarPlaces },
    { "SecondaryTaskbarFollows", func_SecondaryTaskbarFollows },
    { "TrayChevronRestart", func_TrayChevronRestart },
    { "TrayNotifyRegistry", func_TrayNotifyRegistry },
    { "TrayContextMenu", func_TrayContextMenu },
    { "TrayPanelFullScreen", func_TrayPanelFullScreen },
    { "TraySizing", func_TraySizing },
    { "UninstallMatch", func_UninstallMatch },
    { "VolumeOsd", func_VolumeOsd },
    { "WindowTexts", func_WindowTexts },
    { "ZoomedWorkArea", func_ZoomedWorkArea },
    { "AutostartUser", func_AutostartUser },
    { 0, 0 }
};
