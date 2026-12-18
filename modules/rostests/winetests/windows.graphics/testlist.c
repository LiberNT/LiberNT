#define STANDALONE
#include <wine/test.h>

extern void func_capture(void);
extern void func_graphics(void);

const struct test winetest_testlist[] =
{
    { "capture", func_capture },
    { "graphics", func_graphics },
    { 0, 0 }
};
