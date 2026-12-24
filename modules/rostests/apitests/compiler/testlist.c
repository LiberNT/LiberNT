#define STANDALONE
#include <apitest.h>

extern void func_floatconv(void);
extern void func_ms_seh(void);
extern void func_pseh(void);
extern void func_pseh_cpp(void);
extern void func_pseh_filter_reuse(void);
extern void func_seh_context(void);
extern void func_setjmp_align(void);

const struct test winetest_testlist[] =
{
    { "floatconv", func_floatconv },
#ifndef __VS_PROJECT__
#if defined(_MSC_VER) || defined(_M_IX86)
    { "ms-seh", func_ms_seh },
#endif
    { "pseh", func_pseh },
    { "pseh_cpp", func_pseh_cpp },
    { "pseh_filter_reuse", func_pseh_filter_reuse },
#endif /* __VS_PROJECT__ */
    { "seh_context", func_seh_context },
    { "setjmp_align", func_setjmp_align },
    { 0, 0 }
};
