#define STANDALONE
#include <apitest.h>

extern void func_CursorObject(void);

const struct test winetest_testlist[] =
{
    { "CursorObject", func_CursorObject },
    { 0, 0 }
};
