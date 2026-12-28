#define STANDALONE
#include <apitest.h>

extern void func_D3dkmtAdapter(void);
extern void func_D3dkmtDevice(void);
extern void func_D3dkmtTdr(void);
extern void func_D3dkmtAlloc(void);
extern void func_D3dkmtSync(void);
extern void func_D3dkmtDisplay(void);
extern void func_D3dkmtPresent(void);
extern void func_pagingqueue(void);
extern void func_residency(void);
extern void func_gpummu_caps(void);
extern void func_gpuva(void);
extern void func_gpuva_parallel(void);
extern void func_gpuva_reserve_parallel(void);
extern void func_gpuva_spread(void);
extern void func_gpuva_fence(void);
extern void func_gpuva_fence_low(void);
extern void func_gpuva_fence_place(void);
extern void func_gpuva_update(void);
extern void func_basicrender(void);
extern void func_softgpu_lifetime(void);
extern void func_softgpu_occlusion(void);
extern void func_softgpu_tdr(void);
extern void func_softgpu_tdr_held_lock(void);
extern void func_softgpu_tdr_gpuva(void);
extern void func_hwqueue(void);
extern void func_sync2(void);
extern void func_syncver(void);
extern void func_fencestorage(void);
extern void func_videomem(void);
extern void func_enum2(void);
extern void func_context2(void);
extern void func_alloc2(void);
extern void func_keyedmutex(void);
extern void func_overlay(void);
extern void func_power(void);
extern void func_D3dkmtAdapterInfo(void);
extern void func_D3dkmtVBlank(void);
extern void func_adapterclass(void);
extern void func_wddmcaps(void);
extern void func_sharing(void);
extern void func_syncext(void);
extern void func_keyedmutexlife(void);
extern void func_allocstandard(void);
extern void func_allocflags(void);
extern void func_allocpriority(void);
extern void func_allocresidency(void);
extern void func_allocreserve(void);
extern void func_allocdestroy2(void);
extern void func_displayext(void);
extern void func_ownerabi(void);
extern void func_presentext(void);
extern void func_misc(void);
extern void func_teardown(void);
extern void func_renderpath(void);
extern void func_hdgfx_gen(void);
extern void func_hdgfx_gen_session(void);
extern void func_capsaudit(void);
extern void func_umdabi(void);
extern void func_adapterid(void);
extern void func_queryregistry(void);
extern void func_ctxvalidate(void);
extern void func_gpuvareserve(void);
extern void func_broadcast_signal(void);
extern void func_gpusync(void);
extern void func_heldcontext(void);
extern void func_syncshare(void);
extern void func_stubparity(void);
extern void func_badptr(void);
extern void func_ctxflags(void);
extern void func_device_error(void);
extern void func_lost_device_memory(void);
extern void func_offer_flags(void);
extern void func_lost_device_submit(void);
extern void func_offer_state(void);
extern void func_eventcancel(void);
extern void func_scheduling(void);
extern void func_native11(void);
extern void func_resource_min_lod(void);
extern void func_umdcallbacks(void);
extern void func_abifreeze(void);
extern void func_procstress(void);
extern void func_umdload(void);
extern void func_umd2d(void);
extern void func_umdflip(void);
extern void func_renderadapter(void);
extern void func_luidident(void);
extern void func_handletype(void);
extern void func_stalehandle(void);
extern void func_modelistsize(void);
extern void func_gpustats(void);
extern void func_vidmm(void);
extern void func_present(void);
extern void func_dwm(void);
extern void func_refused_redirected_blt(void);
#ifdef REACTOS_D3DKMT_PRIVATE_DWM_TEST
extern void func_dwmdxexport(void);
extern void func_dwmdxabi(void);
extern void func_dwmdxarg(void);
extern void func_dwmdxsurface(void);
extern void func_dwmdxluid(void);
extern void func_dwmdxntuser(void);
#endif
extern void func_cursor(void);
extern void func_display(void);
extern void func_pipeline(void);
extern void func_capture(void);
extern void func_privateioctl(void);
extern void func_fseblock(void);
extern void func_terminalstubs(void);
extern void func_public27(void);
extern void func_cle(void);
extern void func_v3dsmoke(void);
extern void func_soft_icd(void);
extern void func_soft_core(void);
#ifdef REACTOS_D3DKMT_VC4KMT_TEST
extern void func_vc4kmt_smoke(void);
#endif

const struct test winetest_testlist[] =
{
    { "D3dkmtAdapter", func_D3dkmtAdapter },
    { "D3dkmtDevice",  func_D3dkmtDevice },
    { "D3dkmtTdr",     func_D3dkmtTdr },
    { "D3dkmtAlloc",   func_D3dkmtAlloc },
    { "D3dkmtSync",    func_D3dkmtSync },
    { "D3dkmtDisplay", func_D3dkmtDisplay },
    { "gpuva_fence_low", func_gpuva_fence_low },
    { "D3dkmtPresent", func_D3dkmtPresent },
    { "pagingqueue",   func_pagingqueue },
    { "residency",     func_residency },
    { "gpummu_caps",   func_gpummu_caps },
    { "gpuva",         func_gpuva },
    { "gpuva_parallel", func_gpuva_parallel },
    { "gpuva_reserve_parallel", func_gpuva_reserve_parallel },
    { "gpuva_spread", func_gpuva_spread },
    { "gpuva_fence", func_gpuva_fence },
    { "gpuva_fence_place", func_gpuva_fence_place },
    { "gpuva_update", func_gpuva_update },
    { "basicrender", func_basicrender },
    { "softgpu_lifetime", func_softgpu_lifetime },
    { "softgpu_occlusion", func_softgpu_occlusion },
    { "softgpu_tdr", func_softgpu_tdr },
    { "softgpu_tdr_held_lock", func_softgpu_tdr_held_lock },
    { "softgpu_tdr_gpuva", func_softgpu_tdr_gpuva },
    { "hwqueue",       func_hwqueue },
    { "sync2",         func_sync2 },
    { "syncver",       func_syncver },
    { "fencestorage",  func_fencestorage },
    { "videomem",      func_videomem },
    { "enum2",         func_enum2 },
    { "context2",      func_context2 },
    { "alloc2",        func_alloc2 },
    { "keyedmutex",    func_keyedmutex },
    { "overlay",       func_overlay },
    { "power",         func_power },
    { "D3dkmtAdapterInfo", func_D3dkmtAdapterInfo },
    { "D3dkmtVBlank", func_D3dkmtVBlank },
    { "adapterclass",  func_adapterclass },
    { "wddmcaps",      func_wddmcaps },
    { "sharing",       func_sharing },
    { "syncext",       func_syncext },
    { "keyedmutexlife", func_keyedmutexlife },
    { "allocstandard", func_allocstandard },
    { "allocflags",    func_allocflags },
    { "allocpriority", func_allocpriority },
    { "allocresidency", func_allocresidency },
    { "allocreserve",  func_allocreserve },
    { "allocdestroy2", func_allocdestroy2 },
    { "displayext",    func_displayext },
    { "ownerabi",      func_ownerabi },
    { "presentext",    func_presentext },
    { "misc",          func_misc },
    { "teardown",      func_teardown },
    { "renderpath",    func_renderpath },
    { "hdgfx_gen",     func_hdgfx_gen },
    { "hdgfx_gen_session", func_hdgfx_gen_session },
    { "capsaudit",     func_capsaudit },
    { "umdabi",        func_umdabi },
    { "adapterid",     func_adapterid },
    { "queryregistry", func_queryregistry },
    { "ctxvalidate",   func_ctxvalidate },
    { "gpuvareserve",  func_gpuvareserve },
    { "broadcast_signal", func_broadcast_signal },
    { "gpusync",       func_gpusync },
    { "heldcontext",   func_heldcontext },
    { "syncshare",     func_syncshare },
    { "stubparity",    func_stubparity },
    { "badptr",        func_badptr },
    { "ctxflags",      func_ctxflags },
    { "device_error",  func_device_error },
    { "lost_device_memory", func_lost_device_memory },
    { "offer_flags", func_offer_flags },
    { "lost_device_submit", func_lost_device_submit },
    { "offer_state", func_offer_state },
    { "eventcancel",   func_eventcancel },
    { "scheduling",    func_scheduling },
    { "native11",      func_native11 },
    { "resource_min_lod", func_resource_min_lod },
    { "umdcallbacks",  func_umdcallbacks },
    { "abifreeze",     func_abifreeze },
    { "procstress",    func_procstress },
    { "umdload",       func_umdload },
    { "umd2d",         func_umd2d },
    { "umdflip",       func_umdflip },
    { "renderadapter", func_renderadapter },
    { "luidident",     func_luidident },
    { "handletype",    func_handletype },
    { "stalehandle",   func_stalehandle },
    { "modelistsize",  func_modelistsize },
    { "gpustats",      func_gpustats },
    { "vidmm",         func_vidmm },
    { "present",       func_present },
    { "dwm",           func_dwm },
    { "refused_redirected_blt", func_refused_redirected_blt },
#ifdef REACTOS_D3DKMT_PRIVATE_DWM_TEST
    { "dwmdxexport",   func_dwmdxexport },
    { "dwmdxabi",      func_dwmdxabi },
    { "dwmdxarg",      func_dwmdxarg },
    { "dwmdxsurface",  func_dwmdxsurface },
    { "dwmdxluid",     func_dwmdxluid },
    { "dwmdxntuser",   func_dwmdxntuser },
#endif
    { "cursor",        func_cursor },
    { "display",       func_display },
    { "pipeline",      func_pipeline },
    { "capture",       func_capture },
    { "privateioctl",  func_privateioctl },
    { "fseblock",      func_fseblock },
    { "terminalstubs", func_terminalstubs },
    { "public27",      func_public27 },
    { "cle",           func_cle },
    { "v3dsmoke",      func_v3dsmoke },
    { "soft_icd",      func_soft_icd },
    { "soft_core",     func_soft_core },
#ifdef REACTOS_D3DKMT_VC4KMT_TEST
    { "vc4kmt_smoke",  func_vc4kmt_smoke },
#endif
    { 0, 0 }
};
