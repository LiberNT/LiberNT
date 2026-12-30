#define STANDALONE
#include <apitest.h>

extern void func_cdecl(void);
extern void func_native(void);
extern void func_ordinal(void);
extern void func_wow64(void);

const struct test winetest_testlist[] =
{
    { "cdecl", func_cdecl },
    { "native", func_native },
    { "ordinal", func_ordinal },
    { "wow64", func_wow64 },
    { 0, 0 }
};
