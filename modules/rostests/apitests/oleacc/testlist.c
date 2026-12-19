#define STANDALONE
#include <apitest.h>

extern void func_AssistiveUtility(void);
extern void func_CursorObject(void);
extern void func_RoleStateText(void);

const struct test winetest_testlist[] =
{
    { "AssistiveUtility", func_AssistiveUtility },
    { "CursorObject", func_CursorObject },
    { "RoleStateText", func_RoleStateText },
    { 0, 0 }
};
