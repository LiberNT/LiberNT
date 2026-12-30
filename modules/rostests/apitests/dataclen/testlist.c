#define STANDALONE
#include <apitest.h>

extern void func_cleaner(void);

const struct test winetest_testlist[] =
{
    { "cleaner", func_cleaner },
    { 0, 0 }
};
