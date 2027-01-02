#define STANDALONE
#include <apitest.h>

extern void func_imageroot(void);
extern void func_package(void);
extern void func_setupfont(void);
extern void func_stagedir(void);
extern void func_tasklist(void);
extern void func_timezone(void);

const struct test winetest_testlist[] =
{
    { "imageroot", func_imageroot },
    { "package", func_package },
    { "setupfont", func_setupfont },
    { "stagedir", func_stagedir },
    { "tasklist", func_tasklist },
    { "timezone", func_timezone },
    { 0, 0 }
};
