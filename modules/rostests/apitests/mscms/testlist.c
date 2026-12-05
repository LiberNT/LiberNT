#define STANDALONE
#include <apitest.h>

extern void func_WcsEnumProfiles(void);

const struct test winetest_testlist[] =
{
    { "WcsEnumProfiles", func_WcsEnumProfiles },
    { 0, 0 }
};
