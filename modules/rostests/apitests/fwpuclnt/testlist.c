#define STANDALONE
#include <apitest.h>

extern void func_ale(void);
extern void func_CalloutChange(void);
extern void func_DriverOrder(void);
extern void func_FilterGet(void);
extern void func_FilterEnum(void);
extern void func_ProviderContext(void);
extern void func_ProviderGet(void);
extern void func_mpssvc(void);

const struct test winetest_testlist[] =
{
    { "ale", func_ale },
    { "CalloutChange", func_CalloutChange },
    { "DriverOrder", func_DriverOrder },
    { "FilterGet", func_FilterGet },
    { "FilterEnum", func_FilterEnum },
    { "ProviderContext", func_ProviderContext },
    { "ProviderGet", func_ProviderGet },
    { "mpssvc", func_mpssvc },
    { 0, 0 }
};
