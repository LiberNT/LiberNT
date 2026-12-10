#define STANDALONE
#include <apitest.h>

extern void func_bcdedit(void);

const struct test winetest_testlist[] =
{
    { "bcdedit", func_bcdedit },
    { 0, 0 }
};
