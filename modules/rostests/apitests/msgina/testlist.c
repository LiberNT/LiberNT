#define STANDALONE
#include <apitest.h>

extern void func_PowerDialogKeys(void);
extern void func_SecurityScreenKeys(void);
extern void func_ShellDimScreen(void);

const struct test winetest_testlist[] =
{
    { "PowerDialogKeys", func_PowerDialogKeys },
    { "SecurityScreenKeys", func_SecurityScreenKeys },
    { "ShellDimScreen", func_ShellDimScreen },
    { 0, 0 }
};
