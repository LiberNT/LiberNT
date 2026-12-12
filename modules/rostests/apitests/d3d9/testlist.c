#define STANDALONE
#include <wine/test.h>

extern void func_createflags(void);
extern void func_createwindow(void);
extern void func_exmodes(void);
extern void func_hal_render(void);
extern void func_hardening(void);
extern void func_swapchain_resize(void);
extern void func_lockable(void);
extern void func_presentparams(void);
extern void func_updatetexture(void);

extern void func_fallback_gate(void);

const struct test winetest_testlist[] =
{
    { "createflags", func_createflags },
    { "createwindow", func_createwindow },
    { "exmodes", func_exmodes },
    { "hal_render", func_hal_render },
    { "hardening", func_hardening },
    { "swapchain_resize", func_swapchain_resize },
    { "lockable", func_lockable },
    { "presentparams", func_presentparams },
    { "updatetexture", func_updatetexture },

    { "fallback_gate", func_fallback_gate },
    { 0, 0 }
};
