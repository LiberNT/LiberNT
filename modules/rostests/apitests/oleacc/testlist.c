#define STANDALONE
#include <apitest.h>

extern void func_AssistiveUtility(void);
extern void func_CursorObject(void);

const struct test winetest_testlist[] =
{
    { "AssistiveUtility", func_AssistiveUtility },
    { "CursorObject", func_CursorObject },
    { 0, 0 }
};
