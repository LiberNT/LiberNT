#define STANDALONE
#include <apitest.h>

extern void func_PropertyValue(void);

const struct test winetest_testlist[] =
{
    { "PropertyValue", func_PropertyValue },
    { 0, 0 }
};
