#define STANDALONE
#include <apitest.h>

extern void func_DecoderClasses(void);
extern void func_DecoderEnum(void);
extern void func_PMPSession(void);

const struct test winetest_testlist[] =
{
    { "DecoderClasses", func_DecoderClasses },
    { "DecoderEnum", func_DecoderEnum },
    { "PMPSession", func_PMPSession },
    { 0, 0 }
};
