#define STANDALONE
#include <apitest.h>

extern void func_ArrayLifetime(void);
extern void func_BuiltinArguments(void);
extern void func_ObjectLifetime(void);
extern void func_PropertyValue(void);

const struct test winetest_testlist[] =
{
    { "ArrayLifetime", func_ArrayLifetime },
    { "BuiltinArguments", func_BuiltinArguments },
    { "ObjectLifetime", func_ObjectLifetime },
    { "PropertyValue", func_PropertyValue },
    { 0, 0 }
};
