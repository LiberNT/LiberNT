#define STANDALONE
#include <apitest.h>

extern void func_detect(void);

const struct test winetest_testlist[] =
{
    { "detect", func_detect },
    { 0, 0 }
};
