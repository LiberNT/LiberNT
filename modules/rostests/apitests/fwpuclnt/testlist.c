#define STANDALONE
#include <apitest.h>

extern void func_ale(void);
extern void func_DriverOrder(void);
extern void func_FilterGet(void);
extern void func_ProviderContext(void);
extern void func_mpssvc(void);

const struct test winetest_testlist[] =
{
    { "ale", func_ale },
    { "DriverOrder", func_DriverOrder },
    { "FilterGet", func_FilterGet },
    { "ProviderContext", func_ProviderContext },
    { "mpssvc", func_mpssvc },
    { 0, 0 }
};
