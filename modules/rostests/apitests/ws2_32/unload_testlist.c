#define STANDALONE
#include <apitest.h>

extern void func_LibraryUnload(void);

const struct test winetest_testlist[] =
{
    { "LibraryUnload", func_LibraryUnload },
    { 0, 0 }
};
