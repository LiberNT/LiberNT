#define STANDALONE
#include <apitest.h>

extern void func_FileLocation(void);
extern void func_UrlRetrieval(void);

const struct test winetest_testlist[] =
{
    { "FileLocation", func_FileLocation },
    { "UrlRetrieval", func_UrlRetrieval },
    { 0, 0 }
};
