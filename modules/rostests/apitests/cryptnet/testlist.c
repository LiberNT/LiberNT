#define STANDALONE
#include <apitest.h>

extern void func_FileLocation(void);
extern void func_SchemeProvider(void);
extern void func_UrlRetrieval(void);

const struct test winetest_testlist[] =
{
    { "FileLocation", func_FileLocation },
    { "SchemeProvider", func_SchemeProvider },
    { "UrlRetrieval", func_UrlRetrieval },
    { 0, 0 }
};
