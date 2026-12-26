#define STANDALONE
#include <apitest.h>

extern void func_GetAppIDForProcess(void);

const struct test winetest_testlist[] =
{
    { "GetAppIDForProcess", func_GetAppIDForProcess },

    { 0, 0 }
};
