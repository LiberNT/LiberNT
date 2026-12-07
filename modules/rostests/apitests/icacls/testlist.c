#define STANDALONE
#include <apitest.h>

extern void func_IcaclsVerbs(void);

const struct test winetest_testlist[] =
{
    { "IcaclsVerbs", func_IcaclsVerbs },
    { 0, 0 }
};
