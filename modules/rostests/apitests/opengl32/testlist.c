
#define STANDALONE
#include <wine/test.h>

extern void func_sw_evaluator(void);
extern void func_sw_extensions(void);
extern void func_sw_pixelformat(void);
extern void func_wgl_swap_control(void);
extern void func_wgl_desktop(void);
extern void func_wgl_streaming(void);
extern void func_wgl_fence_readback(void);
extern void func_wgl_hidden_present(void);
extern void func_wgl_context_rebind(void);
extern void func_wgl_icd_adapter(void);
extern void func_wgl_registered_icd(void);
extern void func_wgl_flat_shading(void);
extern void func_wgl_font_bitmaps(void);
extern void func_wgl_font_outlines(void);
extern void func_wgl_close_midrender(void);
extern void func_wgl_gears_exit(void);
extern void func_wgl_front_facing(void);
extern void func_wgl_scaled_attrib(void);
extern void func_wgl_depth_blit(void);
extern void func_wgl_color_blit(void);
extern void func_wgl_render(void);
extern void func_wgl_gdi_over_frame(void);
extern void func_wgl_gears(void);
extern void func_wgl_monitor_off(void);
extern void func_wgl_quiet_init(void);
extern void func_wgl_destroyed_window(void);
extern void func_wgl_window_offset(void);
extern void func_wgl_resize(void);
extern void func_wgl_compose_present(void);
extern void func_wgl_share_lists(void);
extern void func_wgl_swap_layers(void);
extern void func_wgl_core_profile(void);

const struct test winetest_testlist[] =
{
    { "sw_evaluator", func_sw_evaluator },
    { "sw_extensions", func_sw_extensions },
    { "sw_pixelformat", func_sw_pixelformat },
    { "wgl_swap_control", func_wgl_swap_control },
    { "wgl_desktop", func_wgl_desktop },
    { "wgl_streaming", func_wgl_streaming },
    { "wgl_fence_readback", func_wgl_fence_readback },
    { "wgl_hidden_present", func_wgl_hidden_present },
    { "wgl_context_rebind", func_wgl_context_rebind },
    { "wgl_icd_adapter", func_wgl_icd_adapter },
    { "wgl_registered_icd", func_wgl_registered_icd },
    { "wgl_flat_shading", func_wgl_flat_shading },
    { "wgl_font_bitmaps", func_wgl_font_bitmaps },
    { "wgl_font_outlines", func_wgl_font_outlines },
    { "wgl_close_midrender", func_wgl_close_midrender },
    { "wgl_gears_exit", func_wgl_gears_exit },
    { "wgl_front_facing", func_wgl_front_facing },
    { "wgl_scaled_attrib", func_wgl_scaled_attrib },
    { "wgl_depth_blit", func_wgl_depth_blit },
    { "wgl_color_blit", func_wgl_color_blit },
    { "wgl_render", func_wgl_render },
    { "wgl_gdi_over_frame", func_wgl_gdi_over_frame },
    { "wgl_gears", func_wgl_gears },
    { "wgl_monitor_off", func_wgl_monitor_off },
    { "wgl_quiet_init", func_wgl_quiet_init },
    { "wgl_destroyed_window", func_wgl_destroyed_window },
    { "wgl_window_offset", func_wgl_window_offset },
    { "wgl_resize", func_wgl_resize },
    { "wgl_compose_present", func_wgl_compose_present },
    { "wgl_share_lists", func_wgl_share_lists },
    { "wgl_swap_layers", func_wgl_swap_layers },
    { "wgl_core_profile", func_wgl_core_profile },

    { 0, 0 }
};
