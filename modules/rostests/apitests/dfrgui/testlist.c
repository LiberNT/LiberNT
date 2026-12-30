#define STANDALONE
#include <apitest.h>

extern void func_window(void);

const struct test winetest_testlist[] =
{
    { "window", func_window },
    { 0, 0 }
};
