#define STANDALONE
#include <apitest.h>

extern void func_lntdock(void);
extern void func_lntdockmotion(void);
extern void func_lnttheme(void);
extern void func_lntrender(void);
extern void func_lnttaskbar(void);
extern void func_lntmaterial(void);
extern void func_lntsettings(void);
extern void func_lntscrim(void);

const struct test winetest_testlist[] =
{
    { "lntdock", func_lntdock },
    { "lntdockmotion", func_lntdockmotion },
    { "lnttheme", func_lnttheme },
    { "lntrender", func_lntrender },
    { "lnttaskbar", func_lnttaskbar },
    { "lntmaterial", func_lntmaterial },
    { "lntsettings", func_lntsettings },
    { "lntscrim", func_lntscrim },
    { 0, 0 }
};
