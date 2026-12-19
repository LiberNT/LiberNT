#define STANDALONE
#include <apitest.h>

extern void func_CardDatabase(void);

const struct test winetest_testlist[] =
{
    { "CardDatabase", func_CardDatabase },
    { 0, 0 }
};
