#define STANDALONE
#include <apitest.h>

extern void func_AnsiNames(void);
extern void func_ConnectString(void);

const struct test winetest_testlist[] =
{
    { "AnsiNames", func_AnsiNames },
    { "ConnectString", func_ConnectString },
    { 0, 0 }
};
