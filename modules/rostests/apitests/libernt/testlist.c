#define STANDALONE
#include <apitest.h>

extern void func_imageroot(void);

const struct test winetest_testlist[] =
{
    { "imageroot", func_imageroot },
    { 0, 0 }
};
