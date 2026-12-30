#define STANDALONE
#include <wine/test.h>

extern void func_adapter_selection(void);
extern void func_block_precision(void);
extern void func_border_colors(void);
extern void func_cb_getters(void);
extern void func_buffer_snorm(void);
extern void func_cb_offset(void);
extern void func_cb_ranges(void);
extern void func_clear_rules(void);
extern void func_clip_cull(void);
extern void func_clip_stages(void);
extern void func_composition_queue(void);
extern void func_context_state(void);
extern void func_clear_view(void);
extern void func_d3d10_ddi(void);
extern void func_shared_open_failure(void);
extern void func_fence_flags(void);
extern void func_fence_order(void);
extern void func_format_rules(void);
extern void func_device_commit(void);
extern void func_coverage(void);
extern void func_depth_views(void);
extern void func_destroy_queued(void);
extern void func_device_flags(void);
extern void func_draw_auto(void);
extern void func_draw_cost(void);
extern void func_enum_devices(void);
extern void func_exit_busy(void);
extern void func_hal_render(void);
extern void func_hal_resource(void);
extern void func_hazards(void);
extern void func_held_release(void);
extern void func_idle_wait(void);
extern void func_indirect_rules(void);
extern void func_map_default(void);
extern void func_map_pitches(void);
extern void func_multisample_targets(void);
extern void func_lost_queries(void);
extern void func_map_rules(void);
extern void func_multithread(void);
extern void func_null_output(void);
extern void func_null_swapchain_desc(void);
extern void func_om_uavs(void);
extern void func_optional_get(void);
extern void func_query_rules(void);
extern void func_render_formats(void);
extern void func_sampling(void);
extern void func_sampling_lod(void);
extern void func_shader_cache(void);
extern void func_shader_inputs(void);
extern void func_shader_methods(void);
extern void func_hlsl_pow_folding(void);
extern void func_shared_flags(void);
extern void func_shared_formats(void);
extern void func_creation_rules(void);
extern void func_cube_sampling(void);
extern void func_d3d10_core(void);
extern void func_d3d10_state(void);
extern void func_on12_rules(void);
extern void func_on12_wrap(void);
extern void func_plane_views(void);
extern void func_predication(void);
extern void func_shared_lifetime(void);
extern void func_so_rules(void);
extern void func_so_stages(void);
extern void func_state_objects(void);
extern void func_state_rules(void);
extern void func_stencil_ref(void);
extern void func_texture_cube(void);
extern void func_texture_interop(void);
extern void func_texture_rules(void);
extern void func_typed_load(void);
extern void func_uav_slots(void);
extern void func_update_rules(void);
extern void func_video_textures(void);
extern void func_va_bits(void);
extern void func_variant_heap(void);
extern void func_keyed_release(void);
extern void func_video_decode(void);
extern void func_video_process(void);
extern void func_vertex_fetch(void);
extern void func_view_formats(void);
extern void func_view_rules(void);
extern void func_viewport_rules(void);
extern void func_warp_device(void);
extern void func_warp_fl11(void);
extern void func_winrt_interop(void);

extern void func_kmt_forwards(void);
extern void func_index_fetch(void);
extern void func_indexed_attributes(void);
extern void func_indirect_draws(void);
extern void func_input_layouts(void);
extern void func_level_11_1(void);
extern void func_depth_rules(void);
extern void func_line_modes(void);
extern void func_line_rules(void);
extern void func_snap_setup(void);
extern void func_so_declarations(void);
extern void func_so_streams(void);
extern void func_so_values(void);
extern void func_sample_rate(void);
extern void func_attribute_eval(void);
extern void func_geometry_patches(void);
extern void func_destroy_memory(void);
extern void func_large_target(void);
const struct test winetest_testlist[] =
{
    { "adapter_selection", func_adapter_selection },
    { "block_precision", func_block_precision },
    { "border_colors", func_border_colors },
    { "cb_getters", func_cb_getters },
    { "buffer_snorm", func_buffer_snorm },
    { "cb_offset", func_cb_offset },
    { "cb_ranges", func_cb_ranges },
    { "clear_rules", func_clear_rules },
    { "clip_cull", func_clip_cull },
    { "clip_stages", func_clip_stages },
    { "composition_queue", func_composition_queue },
    { "context_state", func_context_state },
    { "clear_view", func_clear_view },
    { "d3d10_ddi", func_d3d10_ddi },
    { "shared_open_failure", func_shared_open_failure },
    { "fence_flags", func_fence_flags },
    { "fence_order", func_fence_order },
    { "format_rules", func_format_rules },
    { "device_commit", func_device_commit },
    { "coverage", func_coverage },
    { "depth_views", func_depth_views },
    { "destroy_queued", func_destroy_queued },
    { "device_flags", func_device_flags },
    { "draw_auto", func_draw_auto },
    { "draw_cost", func_draw_cost },
    { "enum_devices", func_enum_devices },
    { "exit_busy", func_exit_busy },
    { "hal_render", func_hal_render },
    { "hal_resource", func_hal_resource },
    { "hazards", func_hazards },
    { "held_release", func_held_release },
    { "idle_wait", func_idle_wait },
    { "indirect_rules", func_indirect_rules },
    { "map_default", func_map_default },
    { "map_pitches", func_map_pitches },
    { "multisample_targets", func_multisample_targets },
    { "lost_queries", func_lost_queries },
    { "map_rules", func_map_rules },
    { "multithread", func_multithread },
    { "null_output", func_null_output },
    { "null_swapchain_desc", func_null_swapchain_desc },
    { "om_uavs", func_om_uavs },
    { "optional_get", func_optional_get },
    { "query_rules", func_query_rules },
    { "render_formats", func_render_formats },
    { "sampling", func_sampling },
    { "sampling_lod", func_sampling_lod },
    { "shader_cache", func_shader_cache },
    { "shader_inputs", func_shader_inputs },
    { "shader_methods", func_shader_methods },
    { "hlsl_pow_folding", func_hlsl_pow_folding },
    { "shared_flags", func_shared_flags },
    { "shared_formats", func_shared_formats },
    { "creation_rules", func_creation_rules },
    { "cube_sampling", func_cube_sampling },
    { "d3d10_core", func_d3d10_core },
    { "d3d10_state", func_d3d10_state },
    { "on12_rules", func_on12_rules },
    { "on12_wrap", func_on12_wrap },
    { "plane_views", func_plane_views },
    { "predication", func_predication },
    { "shared_lifetime", func_shared_lifetime },
    { "so_rules", func_so_rules },
    { "so_stages", func_so_stages },
    { "state_objects", func_state_objects },
    { "state_rules", func_state_rules },
    { "stencil_ref", func_stencil_ref },
    { "texture_cube", func_texture_cube },
    { "texture_interop", func_texture_interop },
    { "texture_rules", func_texture_rules },
    { "typed_load", func_typed_load },
    { "uav_slots", func_uav_slots },
    { "update_rules", func_update_rules },
    { "video_textures", func_video_textures },
    { "va_bits", func_va_bits },
    { "variant_heap", func_variant_heap },
    { "keyed_release", func_keyed_release },
    { "video_decode", func_video_decode },
    { "video_process", func_video_process },
    { "vertex_fetch", func_vertex_fetch },
    { "view_formats", func_view_formats },
    { "view_rules", func_view_rules },
    { "viewport_rules", func_viewport_rules },
    { "warp_device", func_warp_device },
    { "warp_fl11", func_warp_fl11 },
    { "winrt_interop", func_winrt_interop },

    { "kmt_forwards", func_kmt_forwards },
    { "index_fetch", func_index_fetch },
    { "indexed_attributes", func_indexed_attributes },
    { "indirect_draws", func_indirect_draws },
    { "input_layouts", func_input_layouts },
    { "level_11_1", func_level_11_1 },
    { "depth_rules", func_depth_rules },
    { "line_modes", func_line_modes },
    { "line_rules", func_line_rules },
    { "snap_setup", func_snap_setup },
    { "so_declarations", func_so_declarations },
    { "so_streams", func_so_streams },
    { "so_values", func_so_values },
    { "sample_rate", func_sample_rate },
    { "attribute_eval", func_attribute_eval },
    { "geometry_patches", func_geometry_patches },
    { "destroy_memory", func_destroy_memory },
    { "large_target", func_large_target },
    { 0, 0 }
};
