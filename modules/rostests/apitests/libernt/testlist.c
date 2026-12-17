#define STANDALONE
#include <apitest.h>

extern void func_imageroot(void);
extern void func_package(void);
extern void func_setupfont(void);
extern void func_setupstrings(void);
extern void func_stagedir(void);
extern void func_timezone(void);

const struct test winetest_testlist[] =
{
    { "imageroot", func_imageroot },
    { "package", func_package },
    { "setupfont", func_setupfont },
    { "setupstrings", func_setupstrings },
    { "stagedir", func_stagedir },
    { "timezone", func_timezone },
    { 0, 0 }
};
