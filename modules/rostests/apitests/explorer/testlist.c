#define STANDALONE
#include <apitest.h>

extern void func_AddressCommand(void);
extern void func_ExplorerPin(void);
extern void func_FolderNavigation(void);
extern void func_SecondaryTaskbars(void);
extern void func_ClockFont(void);
extern void func_StartButton(void);
extern void func_StartLayout(void);
extern void func_CabinetLayout(void);
extern void func_StartSearchCommand(void);
extern void func_TaskbarGrouping(void);
extern void func_TrayContextMenu(void);
extern void func_TraySizing(void);
extern void func_VolumeOsd(void);

const struct test winetest_testlist[] =
{
    { "AddressCommand", func_AddressCommand },
    { "ExplorerPin", func_ExplorerPin },
    { "FolderNavigation", func_FolderNavigation },
    { "SecondaryTaskbars", func_SecondaryTaskbars },
    { "ClockFont", func_ClockFont },
    { "StartButton", func_StartButton },
    { "StartLayout", func_StartLayout },
    { "CabinetLayout", func_CabinetLayout },
    { "StartSearchCommand", func_StartSearchCommand },
    { "TaskbarGrouping", func_TaskbarGrouping },
    { "TrayContextMenu", func_TrayContextMenu },
    { "TraySizing", func_TraySizing },
    { "VolumeOsd", func_VolumeOsd },
    { 0, 0 }
};
