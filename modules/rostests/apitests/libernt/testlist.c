#define STANDALONE
#include <apitest.h>

extern void func_imageroot(void);
extern void func_setupfont(void);
extern void func_timezone(void);

const struct test winetest_testlist[] =
{
    { "imageroot", func_imageroot },
    { "setupfont", func_setupfont },
    { "timezone", func_timezone },
    { 0, 0 }
};
