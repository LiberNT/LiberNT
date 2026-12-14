#define STANDALONE
#include <wine/test.h>

extern void func_adapter_selection(void);
extern void func_cb_offset(void);
extern void func_clear_view(void);
extern void func_format_rules(void);
extern void func_device_commit(void);
extern void func_device_flags(void);
extern void func_draw_cost(void);
extern void func_enum_devices(void);
extern void func_hal_render(void);
extern void func_hal_resource(void);
extern void func_hazards(void);
extern void func_indirect_rules(void);
extern void func_map_default(void);
extern void func_multithread(void);
extern void func_null_output(void);
extern void func_null_swapchain_desc(void);
extern void func_om_uavs(void);
extern void func_optional_get(void);
extern void func_query_rules(void);
extern void func_render_formats(void);
extern void func_shader_cache(void);
extern void func_hlsl_pow_folding(void);
extern void func_shared_flags(void);
extern void func_so_rules(void);
extern void func_state_rules(void);
extern void func_stencil_ref(void);
extern void func_texture_cube(void);
extern void func_texture_interop(void);
extern void func_texture_rules(void);
extern void func_uav_slots(void);
extern void func_va_bits(void);
extern void func_variant_heap(void);
extern void func_video_decode(void);
extern void func_video_process(void);
extern void func_viewport_rules(void);
extern void func_warp_device(void);
extern void func_warp_fl11(void);
extern void func_winrt_interop(void);

extern void func_kmt_forwards(void);
extern void func_fallback_gate(void);

const struct test winetest_testlist[] =
{
    { "adapter_selection", func_adapter_selection },
    { "cb_offset", func_cb_offset },
    { "clear_view", func_clear_view },
    { "format_rules", func_format_rules },
    { "device_commit", func_device_commit },
    { "device_flags", func_device_flags },
    { "draw_cost", func_draw_cost },
    { "enum_devices", func_enum_devices },
    { "hal_render", func_hal_render },
    { "hal_resource", func_hal_resource },
    { "hazards", func_hazards },
    { "indirect_rules", func_indirect_rules },
    { "map_default", func_map_default },
    { "multithread", func_multithread },
    { "null_output", func_null_output },
    { "null_swapchain_desc", func_null_swapchain_desc },
    { "om_uavs", func_om_uavs },
    { "optional_get", func_optional_get },
    { "query_rules", func_query_rules },
    { "render_formats", func_render_formats },
    { "shader_cache", func_shader_cache },
    { "hlsl_pow_folding", func_hlsl_pow_folding },
    { "shared_flags", func_shared_flags },
    { "so_rules", func_so_rules },
    { "state_rules", func_state_rules },
    { "stencil_ref", func_stencil_ref },
    { "texture_cube", func_texture_cube },
    { "texture_interop", func_texture_interop },
    { "texture_rules", func_texture_rules },
    { "uav_slots", func_uav_slots },
    { "va_bits", func_va_bits },
    { "variant_heap", func_variant_heap },
    { "video_decode", func_video_decode },
    { "video_process", func_video_process },
    { "viewport_rules", func_viewport_rules },
    { "warp_device", func_warp_device },
    { "warp_fl11", func_warp_fl11 },
    { "winrt_interop", func_winrt_interop },

    { "kmt_forwards", func_kmt_forwards },
    { "fallback_gate", func_fallback_gate },
    { 0, 0 }
};
