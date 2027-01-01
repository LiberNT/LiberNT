#define STANDALONE
#include <apitest.h>

extern void func_sagerun(void);

const struct test winetest_testlist[] =
{
    { "sagerun", func_sagerun },
    { 0, 0 }
};
