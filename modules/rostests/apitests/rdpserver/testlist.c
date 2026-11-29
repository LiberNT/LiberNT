#define STANDALONE
#include <apitest.h>

extern void func_BitmapUpdate(void);
extern void func_ClearCodec(void);
extern void func_Zgfx(void);

const struct test winetest_testlist[] =
{
    { "BitmapUpdate", func_BitmapUpdate },
    { "ClearCodec", func_ClearCodec },
    { "Zgfx", func_Zgfx },
    { 0, 0 }
};
