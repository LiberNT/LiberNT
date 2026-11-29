#define STANDALONE
#include <apitest.h>

extern void func_BitmapUpdate(void);
extern void func_Zgfx(void);

const struct test winetest_testlist[] =
{
    { "BitmapUpdate", func_BitmapUpdate },
    { "Zgfx", func_Zgfx },
    { 0, 0 }
};
