#define STANDALONE
#include <apitest.h>

extern void func_SchemaParse(void);
extern void func_ZoneMapping(void);

const struct test winetest_testlist[] =
{
    { "SchemaParse", func_SchemaParse },
    { "ZoneMapping", func_ZoneMapping },
    { 0, 0 }
};
