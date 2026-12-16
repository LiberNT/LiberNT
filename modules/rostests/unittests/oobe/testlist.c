#define STANDALONE
#include <apitest.h>

extern void func_License(void);

const struct test winetest_testlist[] =
{
    { "License", func_License },
    { 0, 0 }
};
