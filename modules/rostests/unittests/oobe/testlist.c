#define STANDALONE
#include <apitest.h>

extern void func_Choice(void);
extern void func_InstallResult(void);
extern void func_License(void);
extern void func_MonoInstall(void);
extern void func_MonoContracts(void);

const struct test winetest_testlist[] =
{
    { "Choice", func_Choice },
    { "InstallResult", func_InstallResult },
    { "License", func_License },
    { "MonoInstall", func_MonoInstall },
    { "MonoContracts", func_MonoContracts },
    { 0, 0 }
};
