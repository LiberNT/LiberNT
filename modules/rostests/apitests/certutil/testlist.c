#define STANDALONE
#include <apitest.h>

extern void func_EncodeDecode(void);
extern void func_UrlCache(void);

const struct test winetest_testlist[] =
{
    { "EncodeDecode", func_EncodeDecode },
    { "UrlCache", func_UrlCache },
    { 0, 0 }
};
