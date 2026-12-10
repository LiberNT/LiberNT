#define STANDALONE
#include <apitest.h>

extern void func_imageroot(void);
extern void func_timezone(void);

const struct test winetest_testlist[] =
{
    { "imageroot", func_imageroot },
    { "timezone", func_timezone },
    { 0, 0 }
};
