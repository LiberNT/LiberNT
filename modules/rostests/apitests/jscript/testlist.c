#define STANDALONE
#include <apitest.h>

extern void func_NumberConversion(void);
extern void func_ScriptLimits(void);

const struct test winetest_testlist[] =
{
    { "NumberConversion", func_NumberConversion },
    { "ScriptLimits", func_ScriptLimits },
    { 0, 0 }
};
