#define STANDALONE
#include <apitest.h>

extern void func_AttributeXml(void);
extern void func_SchemaQName(void);

const struct test winetest_testlist[] =
{
    { "AttributeXml", func_AttributeXml },
    { "SchemaQName", func_SchemaQName },
    { 0, 0 }
};
