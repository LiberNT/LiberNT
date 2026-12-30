#define STANDALONE
#include <apitest.h>

extern void func_ActivationFilter(void);
extern void func_RestrictedErrorInfo(void);

const struct test winetest_testlist[] =
{
    { "ActivationFilter", func_ActivationFilter },
    { "RestrictedErrorInfo", func_RestrictedErrorInfo },
    { 0, 0 }
};
