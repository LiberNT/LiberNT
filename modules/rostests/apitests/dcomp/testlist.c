#define STANDALONE
#include <apitest.h>

extern void func_child_target(void);
extern void func_composition_minimize(void);
extern void func_composition_modechange(void);
extern void func_composition_present(void);
extern void func_dwm_exports(void);
extern void func_noredirection_style(void);
extern void func_noredirection_transparency(void);
extern void func_noredirection_caption(void);
extern void func_noredirection_chrome_and_backdrop(void);
extern void func_shared_resource(void);
extern void func_shared_resource_content(void);
extern void func_shared_visual_handle(void);
extern void func_surface_handle(void);
extern void func_surface_update(void);
extern void func_target_lifetime(void);
extern void func_target_commit(void);
extern void func_visual_input(void);
extern void func_visual_other_device(void);
extern void func_visual_relative(void);
extern void func_visual_reset(void);
extern void func_visual_tree_multi_surface(void);
extern void func_visual_tree_transforms_clip_anim(void);
extern void func_visual_tree_d3d12_composition(void);
extern void func_visual_tree_nested_and_3d_clips(void);
extern void func_visual_tree_cross_adapter_warp(void);
extern void func_visual3_overloads(void);
extern void func_window_surface(void);
extern void func_window_surface_chain(void);
extern void func_window_surface_child_frames(void);
extern void func_window_surface_large(void);
extern void func_window_surface_mutual(void);

const struct test winetest_testlist[] =
{
    { "child_target", func_child_target },
    { "composition_minimize", func_composition_minimize },
    { "composition_modechange", func_composition_modechange },
    { "composition_present", func_composition_present },
    { "dwm_exports", func_dwm_exports },
    { "noredirection_style", func_noredirection_style },
    { "noredirection_transparency", func_noredirection_transparency },
    { "noredirection_caption", func_noredirection_caption },
    { "noredirection_chrome_and_backdrop", func_noredirection_chrome_and_backdrop },
    { "shared_resource", func_shared_resource },
    { "shared_resource_content", func_shared_resource_content },
    { "shared_visual_handle", func_shared_visual_handle },
    { "surface_handle", func_surface_handle },
    { "surface_update", func_surface_update },
    { "target_lifetime", func_target_lifetime },
    { "target_commit", func_target_commit },
    { "visual_input", func_visual_input },
    { "visual_other_device", func_visual_other_device },
    { "visual_relative", func_visual_relative },
    { "visual_reset", func_visual_reset },
    { "visual_tree_multi_surface", func_visual_tree_multi_surface },
    { "visual_tree_transforms_clip_anim", func_visual_tree_transforms_clip_anim },
    { "visual_tree_d3d12_composition", func_visual_tree_d3d12_composition },
    { "visual_tree_nested_and_3d_clips", func_visual_tree_nested_and_3d_clips },
    { "visual_tree_cross_adapter_warp", func_visual_tree_cross_adapter_warp },
    { "visual3_overloads", func_visual3_overloads },
    { "window_surface", func_window_surface },
    { "window_surface_chain", func_window_surface_chain },
    { "window_surface_child_frames", func_window_surface_child_frames },
    { "window_surface_large", func_window_surface_large },
    { "window_surface_mutual", func_window_surface_mutual },
    { 0, 0 }
};
