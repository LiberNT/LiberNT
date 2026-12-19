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
extern void func_lntoptions(void);
extern void func_lntoptionstaskbar(void);
extern void func_lntoptionspopups(void);
extern void func_lntstartpins(void);
extern void func_lntstartrefresh(void);
extern void func_lntpacked(void);
extern void func_lntreads(void);
extern void func_lntbusywindow(void);
extern void func_lntchildwindow(void);
extern void func_lntcaptionwidth(void);
extern void func_lntholdlasts(void);
extern void func_lntreload(void);
extern void func_lntsab(void);
extern void func_lntsabbar(void);
extern void func_lntsabicons(void);
extern void func_lntsabmenu(void);
extern void func_lntsabpanels(void);
extern void func_lntsabpower(void);
extern void func_lntsabshell(void);
extern void func_lntsidebar(void);
extern void func_lntwindow(void);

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
    { "lntoptions", func_lntoptions },
    { "lntoptionstaskbar", func_lntoptionstaskbar },
    { "lntoptionspopups", func_lntoptionspopups },
    { "lntstartpins", func_lntstartpins },
    { "lntstartrefresh", func_lntstartrefresh },
    { "lntpacked", func_lntpacked },
    { "lntreads", func_lntreads },
    { "lntbusywindow", func_lntbusywindow },
    { "lntchildwindow", func_lntchildwindow },
    { "lntcaptionwidth", func_lntcaptionwidth },
    { "lntholdlasts", func_lntholdlasts },
    { "lntreload", func_lntreload },
    { "lntsab", func_lntsab },
    { "lntsabbar", func_lntsabbar },
    { "lntsabicons", func_lntsabicons },
    { "lntsabmenu", func_lntsabmenu },
    { "lntsabpanels", func_lntsabpanels },
    { "lntsabpower", func_lntsabpower },
    { "lntsabshell", func_lntsabshell },
    { "lntsidebar", func_lntsidebar },
    { "lntwindow", func_lntwindow },
    { 0, 0 }
};
