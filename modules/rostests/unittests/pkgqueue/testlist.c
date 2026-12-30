#define STANDALONE
#include <apitest.h>

extern void func_PkgqCache(void);
extern void func_PkgqCore(void);
extern void func_PkgqRun(void);
extern void func_PkgqView(void);

const struct test winetest_testlist[] =
{
    { "PkgqCache", func_PkgqCache },
    { "PkgqCore", func_PkgqCore },
    { "PkgqRun", func_PkgqRun },
    { "PkgqView", func_PkgqView },
    { 0, 0 }
};
