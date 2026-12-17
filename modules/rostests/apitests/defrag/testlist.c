#define STANDALONE
#include <apitest.h>

extern void func_optimize(void);
extern void func_syntax(void);
extern void func_volume(void);

const struct test winetest_testlist[] =
{
    { "optimize", func_optimize },
    { "syntax", func_syntax },
    { "volume", func_volume },
    { 0, 0 }
};
