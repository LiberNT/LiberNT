#define STANDALONE
#include <apitest.h>

extern void func_adapter_removal(void);
extern void func_render_stop(void);
extern void func_format_support(void);
extern void func_stub_surface(void);
extern void func_d3d11_render_probe(void);
extern void func_dwm_render(void);
extern void func_completion_event(void);
extern void func_driver_error(void);
extern void func_held_frame(void);
extern void func_no_compositor(void);
extern void func_removed_state(void);
extern void func_nt_open_bundle(void);
extern void func_adapter_flags(void);
extern void func_factory_status(void);
extern void func_status_events(void);
extern void func_swapchain_rules(void);
extern void func_swapchain_size(void);
extern void func_memory_query_cost(void);
extern void func_mode_change_frame(void);
extern void func_mode_matching(void);
extern void func_d3d11_level9(void);
extern void func_factory_opengl(void);
extern void func_shared_fence(void);
extern void func_fence_neighbors(void);
extern void func_shared_name(void);
extern void func_gpu_priority(void);
extern void func_kmt_outputdupl(void);
extern void func_offer_resources(void);
extern void func_output_desc(void);
extern void func_output_rules(void);
extern void func_subresource_surface(void);
extern void func_swapchain_methods(void);
extern void func_feature_support(void);
extern void func_share_rules(void);
extern void func_shared_dimensions(void);
extern void func_keyedmutex_kill(void);
extern void func_kmt_gamma(void);
extern void func_d3d10_bindings(void);
extern void func_d3d10_create(void);
extern void func_copy_regions(void);
extern void func_adapter_outputs(void);
extern void func_detached_output(void);
extern void func_duplicated_outputs(void);
extern void func_exclusive_frames(void);
extern void func_render_only(void);
extern void func_control_over_frame(void);
extern void func_counters(void);
extern void func_gdi_over_frame(void);
extern void func_query_order(void);
extern void func_composition(void);
extern void func_composition_damage(void);
extern void func_composition_source(void);
extern void func_hwnd_source(void);
extern void func_frameless_present(void);
extern void func_window_cloak(void);
extern void func_window_frames(void);
extern void func_child_frames(void);
extern void func_hwnd_damage(void);
extern void func_window_read(void);
extern void func_print_children(void);
extern void func_print_content(void);
extern void func_print_state(void);
extern void func_composition_lifetime(void);
extern void func_texture_dimensions(void);
extern void func_multisample(void);
extern void func_raster_coverage(void);
extern void func_null_texture(void);
extern void func_buffer_copy(void);
extern void func_copy_depth_stencil(void);
extern void func_volume_readback(void);
extern void func_viewport_levels(void);
extern void func_wait_vblank(void);
extern void func_sampler_default(void);
extern void func_umd_version(void);
extern void func_software_adapter(void);
extern void func_first_adapter(void);
extern void func_adapter_topology(void);
extern void func_swapchain_upload(void);
extern void func_present_options(void);
extern void func_tearing_present(void);
extern void func_factory_media(void);
extern void func_present_interval(void);
extern void func_window_across_displays(void);

const struct test winetest_testlist[] =
{
    { "adapter_removal", func_adapter_removal },
    { "render_stop", func_render_stop },
    { "format_support", func_format_support },
    { "stub_surface", func_stub_surface },
    { "d3d11_render_probe", func_d3d11_render_probe },
    { "dwm_render", func_dwm_render },
    { "completion_event", func_completion_event },
    { "driver_error", func_driver_error },
    { "held_frame", func_held_frame },
    { "no_compositor", func_no_compositor },
    { "removed_state", func_removed_state },
    { "nt_open_bundle", func_nt_open_bundle },
    { "adapter_flags", func_adapter_flags },
    { "factory_status", func_factory_status },
    { "status_events", func_status_events },
    { "swapchain_rules", func_swapchain_rules },
    { "swapchain_size", func_swapchain_size },
    { "memory_query_cost", func_memory_query_cost },
    { "mode_change_frame", func_mode_change_frame },
    { "mode_matching", func_mode_matching },
    { "d3d11_level9", func_d3d11_level9 },
    { "factory_opengl", func_factory_opengl },
    { "shared_fence", func_shared_fence },
    { "fence_neighbors", func_fence_neighbors },
    { "shared_name", func_shared_name },
    { "gpu_priority", func_gpu_priority },
    { "kmt_outputdupl", func_kmt_outputdupl },
    { "offer_resources", func_offer_resources },
    { "output_desc", func_output_desc },
    { "output_rules", func_output_rules },
    { "subresource_surface", func_subresource_surface },
    { "swapchain_methods", func_swapchain_methods },
    { "feature_support", func_feature_support },
    { "share_rules", func_share_rules },
    { "shared_dimensions", func_shared_dimensions },
    { "keyedmutex_kill", func_keyedmutex_kill },
    { "kmt_gamma", func_kmt_gamma },
    { "d3d10_bindings", func_d3d10_bindings },
    { "d3d10_create", func_d3d10_create },
    { "copy_regions", func_copy_regions },
    { "adapter_outputs", func_adapter_outputs },
    { "detached_output", func_detached_output },
    { "duplicated_outputs", func_duplicated_outputs },
    { "exclusive_frames", func_exclusive_frames },
    { "render_only", func_render_only },
    { "control_over_frame", func_control_over_frame },
    { "counters", func_counters },
    { "gdi_over_frame", func_gdi_over_frame },
    { "query_order", func_query_order },
    { "composition", func_composition },
    { "composition_damage", func_composition_damage },
    { "composition_source", func_composition_source },
    { "hwnd_source", func_hwnd_source },
    { "frameless_present", func_frameless_present },
    { "window_cloak", func_window_cloak },
    { "window_frames", func_window_frames },
    { "child_frames", func_child_frames },
    { "hwnd_damage", func_hwnd_damage },
    { "window_read", func_window_read },
    { "print_children", func_print_children },
    { "print_content", func_print_content },
    { "print_state", func_print_state },
    { "composition_lifetime", func_composition_lifetime },
    { "texture_dimensions", func_texture_dimensions },
    { "multisample", func_multisample },
    { "raster_coverage", func_raster_coverage },
    { "null_texture", func_null_texture },
    { "buffer_copy", func_buffer_copy },
    { "copy_depth_stencil", func_copy_depth_stencil },
    { "volume_readback", func_volume_readback },
    { "viewport_levels", func_viewport_levels },
    { "wait_vblank", func_wait_vblank },
    { "sampler_default", func_sampler_default },
    { "umd_version", func_umd_version },
    { "software_adapter", func_software_adapter },
    { "first_adapter", func_first_adapter },
    { "adapter_topology", func_adapter_topology },
    { "swapchain_upload", func_swapchain_upload },
    { "present_options", func_present_options },
    { "tearing_present", func_tearing_present },
    { "factory_media", func_factory_media },
    { "present_interval", func_present_interval },
    { "window_across_displays", func_window_across_displays },
    { 0, 0 }
};
