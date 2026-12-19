#define STANDALONE
#include <apitest.h>

extern void func_IsWellFormedTag(void);

const struct test winetest_testlist[] =
{
    { "IsWellFormedTag", func_IsWellFormedTag },
    { 0, 0 }
};
