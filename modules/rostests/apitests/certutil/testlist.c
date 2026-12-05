#define STANDALONE
#include <apitest.h>

extern void func_EncodeDecode(void);

const struct test winetest_testlist[] =
{
    { "EncodeDecode", func_EncodeDecode },
    { 0, 0 }
};
