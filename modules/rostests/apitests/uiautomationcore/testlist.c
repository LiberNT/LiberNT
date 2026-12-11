#define STANDALONE
#include <apitest.h>

extern void func_StringProperties(void);
extern void func_CacheRequest(void);
extern void func_AnnotationPattern(void);

extern void func_StylesPattern(void);

const struct test winetest_testlist[] =
{
    { "StringProperties", func_StringProperties },
    { "CacheRequest", func_CacheRequest },
    { "AnnotationPattern", func_AnnotationPattern },
    { "StylesPattern", func_StylesPattern },
    { 0, 0 }
};
