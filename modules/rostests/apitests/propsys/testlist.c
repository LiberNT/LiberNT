
#define STANDALONE
#include <apitest.h>

extern void func_PropertyDescriptionList(void);
extern void func_PropertySchemaDump(void);
extern void func_PSPropertyBag(void);
extern void func_StringVectorBuffer(void);

const struct test winetest_testlist[] =
{
    { "PropertyDescriptionList", func_PropertyDescriptionList },
    { "PropertySchemaDump", func_PropertySchemaDump },
    { "PSPropertyBag", func_PSPropertyBag },
    { "StringVectorBuffer", func_StringVectorBuffer },
    { 0, 0 }
};
