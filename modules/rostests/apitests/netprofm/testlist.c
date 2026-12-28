#define STANDALONE
#include <apitest.h>

extern void func_GetCost(void);
extern void func_InternetConnectivity(void);
extern void func_Service(void);

const struct test winetest_testlist[] =
{
    { "GetCost", func_GetCost },
    { "InternetConnectivity", func_InternetConnectivity },
    { "Service", func_Service },

    { 0, 0 }
};
