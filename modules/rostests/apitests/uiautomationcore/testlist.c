#define STANDALONE
#include <apitest.h>

extern void func_StringProperties(void);
extern void func_CacheRequest(void);
extern void func_AnnotationPattern(void);

const struct test winetest_testlist[] =
{
    { "StringProperties", func_StringProperties },
    { "CacheRequest", func_CacheRequest },
    { "AnnotationPattern", func_AnnotationPattern },
    { 0, 0 }
};
