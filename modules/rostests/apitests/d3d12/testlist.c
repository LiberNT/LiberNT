/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 test list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_allocator(void);
extern void func_barrier(void);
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
extern void func_device(void);
extern void func_devlevel(void);
extern void func_dred(void);
extern void func_emptyclient(void);
extern void func_factory(void);
extern void func_fencekill(void);
extern void func_mesh(void);
extern void func_feedback(void);
extern void func_features(void);
extern void func_formatsupport(void);
extern void func_heapdesc(void);
extern void func_heaps(void);
extern void func_interfaces(void);
extern void func_nulloutput(void);
extern void func_packedyuv(void);
extern void func_pipeline(void);
extern void func_pipelib(void);
extern void func_placedres(void);
extern void func_presentwait(void);
extern void func_psodesc(void);
extern void func_queryheap(void);
extern void func_queue(void);
extern void func_queuedesc(void);
extern void func_raster(void);
extern void func_relaxed(void);
extern void func_renderpass(void);
extern void func_resdesc(void);
extern void func_rootblob(void);
extern void func_rootsig(void);
extern void func_rsserial(void);
extern void func_rootstate(void);
extern void func_sampler(void);
extern void func_sharedfence(void);
extern void func_stablepower(void);
extern void func_swapchain(void);
extern void func_swapformat(void);
extern void func_swizzle(void);
extern void func_tier_dispatch(void);
extern void func_topology(void);
extern void func_uav(void);
extern void func_uavclear(void);
extern void func_versions(void);
extern void func_viewdesc(void);
extern void func_viewdesc_srv(void);
extern void func_viewdesc_uav(void);
extern void func_viewdesc_targets(void);
extern void func_video(void);
extern void func_viewinst(void);
extern void func_vkinstance(void);
extern void func_vkinstance_failed(void);
extern void func_vrs(void);

extern void func_fallback_gate(void);

const struct test winetest_testlist[] =
{
    { "allocator", func_allocator },
    { "barrier", func_barrier },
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
    { "device", func_device },
    { "devlevel", func_devlevel },
    { "dred", func_dred },
    { "emptyclient", func_emptyclient },
    { "factory", func_factory },
    { "fencekill", func_fencekill },
    { "mesh", func_mesh },
    { "feedback", func_feedback },
    { "features", func_features },
    { "formatsupport", func_formatsupport },
    { "heapdesc", func_heapdesc },
    { "heaps", func_heaps },
    { "interfaces", func_interfaces },
    { "nulloutput", func_nulloutput },
    { "packedyuv", func_packedyuv },
    { "pipeline", func_pipeline },
    { "pipelib", func_pipelib },
    { "placedres", func_placedres },
    { "presentwait", func_presentwait },
    { "psodesc", func_psodesc },
    { "queryheap", func_queryheap },
    { "queue", func_queue },
    { "queuedesc", func_queuedesc },
    { "raster", func_raster },
    { "relaxed", func_relaxed },
    { "renderpass", func_renderpass },
    { "resdesc", func_resdesc },
    { "rootblob", func_rootblob },
    { "rootsig", func_rootsig },
    { "rsserial", func_rsserial },
    { "rootstate", func_rootstate },
    { "sampler", func_sampler },
    { "sharedfence", func_sharedfence },
    { "stablepower", func_stablepower },
    { "swapchain", func_swapchain },
    { "swapformat", func_swapformat },
    { "swizzle", func_swizzle },
    { "tier_dispatch", func_tier_dispatch },
    { "topology", func_topology },
    { "uav", func_uav },
    { "uavclear", func_uavclear },
    { "versions", func_versions },
    { "viewdesc", func_viewdesc },
    { "viewdesc_srv", func_viewdesc_srv },
    { "viewdesc_uav", func_viewdesc_uav },
    { "viewdesc_targets", func_viewdesc_targets },
    { "video", func_video },
    { "viewinst", func_viewinst },
    { "vkinstance", func_vkinstance },
    { "vkinstance_failed", func_vkinstance_failed },
    { "vrs", func_vrs },
    { "fallback_gate", func_fallback_gate },
    { 0, 0 }
};
