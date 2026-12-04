#define STANDALONE
#include <apitest.h>

extern void func_PkgqCore(void);
extern void func_PkgqRun(void);

const struct test winetest_testlist[] =
{
    { "PkgqCore", func_PkgqCore },
    { "PkgqRun", func_PkgqRun },
    { 0, 0 }
};
