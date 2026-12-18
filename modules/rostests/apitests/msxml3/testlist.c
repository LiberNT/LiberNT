#define STANDALONE
#include <apitest.h>

extern void func_AttributeXml(void);

const struct test winetest_testlist[] =
{
    { "AttributeXml", func_AttributeXml },
    { 0, 0 }
};
