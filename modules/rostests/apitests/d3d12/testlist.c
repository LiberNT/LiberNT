/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 test list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_alias_barrier(void);
extern void func_allocator(void);
extern void func_barrier(void);
extern void func_blend_rules(void);
extern void func_coverage(void);
extern void func_budget(void);
extern void func_bgwork(void);
extern void func_blend(void);
extern void func_bundle(void);
extern void func_capsuse(void);
extern void func_cmdsig(void);
extern void func_committed(void);
extern void func_composition(void);
extern void func_contexts(void);
extern void func_createlayout(void);
extern void func_ddibuild(void);
extern void func_descheap(void);
extern void func_descriptor_tables(void);
extern void func_device(void);
extern void func_devlevel(void);
extern void func_driver_parts(void);
extern void func_evict_queued(void);
extern void func_held_queue(void);
extern void func_dred(void);
extern void func_emptyclient(void);
extern void func_factory(void);
extern void func_fencekill(void);
extern void func_clear_formats(void);
extern void func_clip_cull(void);
extern void func_line_modes(void);
extern void func_list_rules(void);
extern void func_sample_rate(void);
extern void func_indexed_resources(void);
extern void func_depth_views(void);
extern void func_resolve(void);
extern void func_mesh(void);
extern void func_feedback(void);
extern void func_features(void);
extern void func_formatsupport(void);
extern void func_heapdesc(void);
extern void func_heaps(void);
extern void func_heaps_parallel(void);
extern void func_interfaces(void);
extern void func_legacy_barriers(void);
extern void func_nulloutput(void);
extern void func_packedyuv(void);
extern void func_pipeline(void);
extern void func_pipelib(void);
extern void func_placedres(void);
extern void func_planar(void);
extern void func_predication(void);
extern void func_present_data(void);
extern void func_presentwait(void);
extern void func_psodesc(void);
extern void func_queryheap(void);
extern void func_queue(void);
extern void func_queuedesc(void);
extern void func_raster(void);
extern void func_relaxed(void);
extern void func_renderpass(void);
extern void func_resdesc(void);
extern void func_resource_formats(void);
extern void func_rootblob(void);
extern void func_rootsig(void);
extern void func_rsserial(void);
extern void func_rootstate(void);
extern void func_sampler(void);
extern void func_sampling(void);
extern void func_sampling_lod(void);
extern void func_shaderops(void);
extern void func_so_stages(void);
extern void func_so_declarations(void);
extern void func_so_streams(void);
extern void func_so_values(void);
extern void func_stage_linkage(void);
extern void func_creation_states(void);
extern void func_footprints(void);
extern void func_index_fetch(void);
extern void func_indirect_args(void);
extern void func_input_layouts(void);
extern void func_forced_samples(void);
extern void func_depth_rules(void);
extern void func_shared_shapes(void);
extern void func_hull_index(void);
extern void func_sharedfence(void);
extern void func_removed_calls(void);
extern void func_stablepower(void);
extern void func_swapchain(void);
extern void func_swapformat(void);
extern void func_swizzle(void);
extern void func_tier_dispatch(void);
extern void func_topology(void);
extern void func_typed_load(void);
extern void func_uav(void);
extern void func_uavclear(void);
extern void func_versions(void);
extern void func_vertex_fetch(void);
extern void func_viewdesc(void);
extern void func_viewdesc_srv(void);
extern void func_viewdesc_uav(void);
extern void func_viewdesc_targets(void);
extern void func_video(void);
extern void func_viewinst(void);
extern void func_vkinstance(void);
extern void func_vkinstance_failed(void);
extern void func_clear_state(void);
extern void func_raytracing(void);
extern void func_removedfence(void);
extern void func_shader_root_signature(void);
extern void func_state_objects(void);
extern void func_shading_rates(void);
extern void func_vkswapchain(void);
extern void func_vrs(void);
extern void func_word_views(void);
extern void func_warp(void);

const struct test winetest_testlist[] =
{
    { "alias_barrier", func_alias_barrier },
    { "allocator", func_allocator },
    { "barrier", func_barrier },
    { "blend_rules", func_blend_rules },
    { "coverage", func_coverage },
    { "budget", func_budget },
    { "bgwork", func_bgwork },
    { "blend", func_blend },
    { "bundle", func_bundle },
    { "capsuse", func_capsuse },
    { "cmdsig", func_cmdsig },
    { "committed", func_committed },
    { "composition", func_composition },
    { "contexts", func_contexts },
    { "createlayout", func_createlayout },
    { "ddibuild", func_ddibuild },
    { "descheap", func_descheap },
    { "descriptor_tables", func_descriptor_tables },
    { "device", func_device },
    { "devlevel", func_devlevel },
    { "driver_parts", func_driver_parts },
    { "evict_queued", func_evict_queued },
    { "held_queue", func_held_queue },
    { "dred", func_dred },
    { "emptyclient", func_emptyclient },
    { "factory", func_factory },
    { "fencekill", func_fencekill },
    { "clear_formats", func_clear_formats },
    { "clip_cull", func_clip_cull },
    { "line_modes", func_line_modes },
    { "list_rules", func_list_rules },
    { "sample_rate", func_sample_rate },
    { "indexed_resources", func_indexed_resources },
    { "depth_views", func_depth_views },
    { "resolve", func_resolve },
    { "mesh", func_mesh },
    { "feedback", func_feedback },
    { "features", func_features },
    { "formatsupport", func_formatsupport },
    { "heapdesc", func_heapdesc },
    { "heaps", func_heaps },
    { "heaps_parallel", func_heaps_parallel },
    { "interfaces", func_interfaces },
    { "legacy_barriers", func_legacy_barriers },
    { "nulloutput", func_nulloutput },
    { "packedyuv", func_packedyuv },
    { "pipeline", func_pipeline },
    { "pipelib", func_pipelib },
    { "placedres", func_placedres },
    { "planar", func_planar },
    { "predication", func_predication },
    { "present_data", func_present_data },
    { "presentwait", func_presentwait },
    { "psodesc", func_psodesc },
    { "queryheap", func_queryheap },
    { "queue", func_queue },
    { "queuedesc", func_queuedesc },
    { "raster", func_raster },
    { "relaxed", func_relaxed },
    { "renderpass", func_renderpass },
    { "resdesc", func_resdesc },
    { "resource_formats", func_resource_formats },
    { "rootblob", func_rootblob },
    { "rootsig", func_rootsig },
    { "rsserial", func_rsserial },
    { "rootstate", func_rootstate },
    { "sampler", func_sampler },
    { "sampling", func_sampling },
    { "sampling_lod", func_sampling_lod },
    { "shaderops", func_shaderops },
    { "so_stages", func_so_stages },
    { "so_declarations", func_so_declarations },
    { "so_streams", func_so_streams },
    { "so_values", func_so_values },
    { "stage_linkage", func_stage_linkage },
    { "creation_states", func_creation_states },
    { "footprints", func_footprints },
    { "index_fetch", func_index_fetch },
    { "indirect_args", func_indirect_args },
    { "input_layouts", func_input_layouts },
    { "forced_samples", func_forced_samples },
    { "depth_rules", func_depth_rules },
    { "shared_shapes", func_shared_shapes },
    { "hull_index", func_hull_index },
    { "sharedfence", func_sharedfence },
    { "removed_calls", func_removed_calls },
    { "stablepower", func_stablepower },
    { "swapchain", func_swapchain },
    { "swapformat", func_swapformat },
    { "swizzle", func_swizzle },
    { "tier_dispatch", func_tier_dispatch },
    { "topology", func_topology },
    { "typed_load", func_typed_load },
    { "uav", func_uav },
    { "uavclear", func_uavclear },
    { "versions", func_versions },
    { "vertex_fetch", func_vertex_fetch },
    { "viewdesc", func_viewdesc },
    { "viewdesc_srv", func_viewdesc_srv },
    { "viewdesc_uav", func_viewdesc_uav },
    { "viewdesc_targets", func_viewdesc_targets },
    { "video", func_video },
    { "viewinst", func_viewinst },
    { "vkinstance", func_vkinstance },
    { "vkinstance_failed", func_vkinstance_failed },
    { "clear_state", func_clear_state },
    { "raytracing", func_raytracing },
    { "removedfence", func_removedfence },
    { "shader_root_signature", func_shader_root_signature },
    { "state_objects", func_state_objects },
    { "shading_rates", func_shading_rates },
    { "vkswapchain", func_vkswapchain },
    { "vrs", func_vrs },
    { "word_views", func_word_views },
    { "warp", func_warp },
    { 0, 0 }
};
