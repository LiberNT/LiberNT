#define STANDALONE
#include <apitest.h>

extern void func_AttributeXml(void);
extern void func_SchemaQName(void);
extern void func_TextNodeValue(void);

const struct test winetest_testlist[] =
{
    { "AttributeXml", func_AttributeXml },
    { "SchemaQName", func_SchemaQName },
    { "TextNodeValue", func_TextNodeValue },
    { 0, 0 }
};
