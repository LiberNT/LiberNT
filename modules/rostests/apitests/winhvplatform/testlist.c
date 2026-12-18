#define STANDALONE
#include <apitest.h>

extern void func_RunVirtualProcessor(void);

const struct test winetest_testlist[] =
{
    { "RunVirtualProcessor", func_RunVirtualProcessor },
    { 0, 0 }
};
