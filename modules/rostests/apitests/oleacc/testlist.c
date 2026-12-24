#define STANDALONE
#include <apitest.h>

extern void func_CursorObject(void);
extern void func_RoleStateText(void);
extern void func_WindowName(void);

const struct test winetest_testlist[] =
{
    { "CursorObject", func_CursorObject },
    { "RoleStateText", func_RoleStateText },
    { "WindowName", func_WindowName },
    { 0, 0 }
};
