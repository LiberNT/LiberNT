#define STANDALONE
#include <apitest.h>

extern void func_VerifyContext(void);

const struct test winetest_testlist[] =
{
    { "VerifyContext", func_VerifyContext },
    { 0, 0 }
};
