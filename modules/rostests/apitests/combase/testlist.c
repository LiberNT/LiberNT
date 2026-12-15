#define STANDALONE
#include <apitest.h>

extern void func_RestrictedErrorInfo(void);

const struct test winetest_testlist[] =
{
    { "RestrictedErrorInfo", func_RestrictedErrorInfo },
    { 0, 0 }
};
