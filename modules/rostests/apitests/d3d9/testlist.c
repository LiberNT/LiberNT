#define STANDALONE
#include <wine/test.h>

extern void func_adapter_identity(void);
extern void func_alpha_reference(void);
extern void func_autogen_mips(void);
extern void func_clip_planes(void);
extern void func_createflags(void);
extern void func_createwindow(void);
extern void func_debug_exports(void);
extern void func_d3dx_imports(void);
extern void func_dxgi_identity(void);
extern void func_exmodes(void);
extern void func_fullscreen_rules(void);
extern void func_fullscreen_window(void);
extern void func_garbage_floats(void);
extern void func_garbage_states(void);
extern void func_primitive_types(void);
extern void func_hal_render(void);
extern void func_hardening(void);
extern void func_queries(void);
extern void func_swapchain_resize(void);
extern void func_lockable(void);
extern void func_lockable_depth(void);
extern void func_present_interval(void);
extern void func_presentparams(void);
extern void func_translation(void);
extern void func_updatetexture(void);

const struct test winetest_testlist[] =
{
    { "adapter_identity", func_adapter_identity },
    { "alpha_reference", func_alpha_reference },
    { "autogen_mips", func_autogen_mips },
    { "clip_planes", func_clip_planes },
    { "createflags", func_createflags },
    { "createwindow", func_createwindow },
    { "debug_exports", func_debug_exports },
    { "d3dx_imports", func_d3dx_imports },
    { "dxgi_identity", func_dxgi_identity },
    { "exmodes", func_exmodes },
    { "fullscreen_rules", func_fullscreen_rules },
    { "fullscreen_window", func_fullscreen_window },
    { "garbage_floats", func_garbage_floats },
    { "garbage_states", func_garbage_states },
    { "primitive_types", func_primitive_types },
    { "hal_render", func_hal_render },
    { "hardening", func_hardening },
    { "queries", func_queries },
    { "swapchain_resize", func_swapchain_resize },
    { "lockable", func_lockable },
    { "lockable_depth", func_lockable_depth },
    { "present_interval", func_present_interval },
    { "presentparams", func_presentparams },
    { "translation", func_translation },
    { "updatetexture", func_updatetexture },

    { 0, 0 }
};
