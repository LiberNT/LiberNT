#define STANDALONE
#include <apitest.h>

extern void func_composition_minimize(void);
extern void func_composition_modechange(void);
extern void func_composition_present(void);
extern void func_noredirection_style(void);
extern void func_noredirection_transparency(void);
extern void func_surface_handle(void);
extern void func_target_lifetime(void);
extern void func_target_commit(void);
extern void func_visual_reset(void);
extern void func_visual3_overloads(void);

const struct test winetest_testlist[] =
{
    { "composition_minimize", func_composition_minimize },
    { "composition_modechange", func_composition_modechange },
    { "composition_present", func_composition_present },
    { "noredirection_style", func_noredirection_style },
    { "noredirection_transparency", func_noredirection_transparency },
    { "surface_handle", func_surface_handle },
    { "target_lifetime", func_target_lifetime },
    { "target_commit", func_target_commit },
    { "visual_reset", func_visual_reset },
    { "visual3_overloads", func_visual3_overloads },
    { 0, 0 }
};
