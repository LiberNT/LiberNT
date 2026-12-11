#define STANDALONE
#include <apitest.h>

extern void func_AddressCommand(void);
extern void func_ExplorerPin(void);
extern void func_DisplayChangeInDisplayChange(void);
extern void func_FolderNavigation(void);
extern void func_MinimizeTarget(void);
extern void func_SecondaryTaskbarStays(void);
extern void func_SecondaryTaskbars(void);
extern void func_StartButton(void);
extern void func_StartOnSecondaryTaskbar(void);
extern void func_StartSearchCommand(void);
extern void func_TaskbarGrouping(void);
extern void func_TrayContextMenu(void);
extern void func_TraySizing(void);
extern void func_VolumeOsd(void);

const struct test winetest_testlist[] =
{
    { "AddressCommand", func_AddressCommand },
    { "ExplorerPin", func_ExplorerPin },
    { "DisplayChangeInDisplayChange", func_DisplayChangeInDisplayChange },
    { "FolderNavigation", func_FolderNavigation },
    { "MinimizeTarget", func_MinimizeTarget },
    { "SecondaryTaskbarStays", func_SecondaryTaskbarStays },
    { "SecondaryTaskbars", func_SecondaryTaskbars },
    { "StartButton", func_StartButton },
    { "StartOnSecondaryTaskbar", func_StartOnSecondaryTaskbar },
    { "StartSearchCommand", func_StartSearchCommand },
    { "TaskbarGrouping", func_TaskbarGrouping },
    { "TrayContextMenu", func_TrayContextMenu },
    { "TraySizing", func_TraySizing },
    { "VolumeOsd", func_VolumeOsd },
    { 0, 0 }
};
