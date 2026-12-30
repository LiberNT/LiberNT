#define STANDALONE
#include <apitest.h>

extern void func_FirewallElevation(void);
extern void func_FirewallRules(void);

const struct test winetest_testlist[] =
{
    { "FirewallElevation", func_FirewallElevation },
    { "FirewallRules", func_FirewallRules },
    { 0, 0 }
};
