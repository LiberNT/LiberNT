#define STANDALONE
#include <apitest.h>

extern void func_wminet_utils(void);

const struct test winetest_testlist[] =
{
    { "wminet_utils", func_wminet_utils },

    { 0, 0 }
};
