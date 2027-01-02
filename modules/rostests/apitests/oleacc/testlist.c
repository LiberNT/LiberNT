#define STANDALONE
#include <apitest.h>

extern void func_ControlAcc(void);
extern void func_TVProbe(void);
extern void func_CursorObject(void);
extern void func_RoleStateText(void);

const struct test winetest_testlist[] =
{
    { "ControlAcc", func_ControlAcc },
    { "TVProbe", func_TVProbe },
    { "CursorObject", func_CursorObject },
    { "RoleStateText", func_RoleStateText },
    { 0, 0 }
};
