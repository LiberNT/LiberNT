#define STANDALONE
#include <apitest.h>

extern void func_Arguments(void);
extern void func_DXCoreCreateAdapterFactory(void);
extern void func_DisplayOnly(void);
extern void func_Exports(void);

const struct test winetest_testlist[] =
{
    { "Arguments", func_Arguments },
    { "DXCoreCreateAdapterFactory", func_DXCoreCreateAdapterFactory },
    { "DisplayOnly", func_DisplayOnly },
    { "Exports", func_Exports },
    { 0, 0 }
};
