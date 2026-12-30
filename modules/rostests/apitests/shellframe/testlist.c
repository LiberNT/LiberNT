#define STANDALONE
#include <apitest.h>

extern void func_GlassContent(void);
extern void func_DarkFrame(void);
extern void func_GlassText(void);
extern void func_GlassTextContent(void);
extern void func_GlassTone(void);

const struct test winetest_testlist[] =
{
    { "GlassContent", func_GlassContent },
    { "DarkFrame", func_DarkFrame },
    { "GlassText", func_GlassText },
    { "GlassTextContent", func_GlassTextContent },
    { "GlassTone", func_GlassTone },
    { 0, 0 }
};
