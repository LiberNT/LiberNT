#define STANDALONE
#include <apitest.h>

extern void func_DisplayProfile(void);
extern void func_WcsEnumProfiles(void);

const struct test winetest_testlist[] =
{
    { "DisplayProfile", func_DisplayProfile },
    { "WcsEnumProfiles", func_WcsEnumProfiles },
    { 0, 0 }
};
