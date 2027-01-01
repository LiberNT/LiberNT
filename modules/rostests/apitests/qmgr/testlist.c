#define STANDALONE
#include <apitest.h>

extern void func_Transfer(void);

const struct test winetest_testlist[] =
{
    { "Transfer", func_Transfer },
    { 0, 0 }
};
