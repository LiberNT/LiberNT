#define STANDALONE
#include <apitest.h>

extern void func_FirewallRules(void);

const struct test winetest_testlist[] =
{
    { "FirewallRules", func_FirewallRules },
    { 0, 0 }
};
