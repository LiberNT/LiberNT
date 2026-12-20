#define STANDALONE
#include <apitest.h>

extern void func_BackgroundApply(void);
extern void func_BlankScreenSaver(void);
extern void func_ScreenSaverNames(void);
extern void func_TextScreenSaver(void);

const struct test winetest_testlist[] =
{
    { "BackgroundApply", func_BackgroundApply },
    { "BlankScreenSaver", func_BlankScreenSaver },
    { "ScreenSaverNames", func_ScreenSaverNames },
    { "TextScreenSaver", func_TextScreenSaver },
    { 0, 0 }
};
