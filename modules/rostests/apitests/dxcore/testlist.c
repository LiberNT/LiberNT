#define STANDALONE
#include <apitest.h>

extern void func_Arguments(void);
extern void func_Attributes(void);
extern void func_DXCoreCreateAdapterFactory(void);
extern void func_DisplayOnly(void);
extern void func_Exports(void);
extern void func_OwnEntries(void);
extern void func_Rules(void);

const struct test winetest_testlist[] =
{
    { "Arguments", func_Arguments },
    { "Attributes", func_Attributes },
    { "DXCoreCreateAdapterFactory", func_DXCoreCreateAdapterFactory },
    { "DisplayOnly", func_DisplayOnly },
    { "Exports", func_Exports },
    { "OwnEntries", func_OwnEntries },
    { "Rules", func_Rules },
    { 0, 0 }
};
