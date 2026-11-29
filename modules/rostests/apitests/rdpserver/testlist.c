#define STANDALONE
#include <apitest.h>

extern void func_BitmapUpdate(void);

const struct test winetest_testlist[] =
{
    { "BitmapUpdate", func_BitmapUpdate },
    { 0, 0 }
};
