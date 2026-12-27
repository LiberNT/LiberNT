#define STANDALONE
#include <apitest.h>

extern void func_InternetShortcutIcon(void);
extern void func_InternetShortcutSave(void);
extern void func_WebBrowserNavigate(void);

const struct test winetest_testlist[] =
{
    { "InternetShortcutIcon", func_InternetShortcutIcon },
    { "InternetShortcutSave", func_InternetShortcutSave },
    { "WebBrowserNavigate", func_WebBrowserNavigate },
    { 0, 0 }
};
