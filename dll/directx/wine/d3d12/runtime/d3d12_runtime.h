/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validation shared by the Direct3D 12 back ends before they handle a call
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

struct d3d12_runtime_callbacks
{
    BOOL (*video_list_type_supported)(void *context, D3D12_COMMAND_LIST_TYPE type, BOOL queue);
    HRESULT (*check_feature)(void *context, D3D12_FEATURE feature, void *data, UINT size);
};

struct d3d12_runtime_formats
{
    UINT support1[DXGI_FORMAT_B4G4R4A4_UNORM + 1];
};

struct d3d12_runtime
{
    const struct d3d12_runtime_callbacks *callbacks;
    void *context;
    HRESULT *removed_reason;
    UINT node_count;
    BOOL anisotropic_point_mip;
    BOOL mesh_shaders;
    BOOL dynamic_pipeline_flags;
    UINT outputless_sample_counts;
    UINT max_sampler_heap_size;
    UINT resource_heap_tier;
    BOOL uma;
    BOOL gpu_upload_heaps;
    BOOL unrestricted_copy_pitch;
    UINT sample_positions_tier;
    UINT tiled_resources_tier;
    UINT sampler_feedback_tier;
    BOOL writeable_msaa;
    BOOL depth_unordered_access;
    BOOL depth_stencil_interleaved;
    BOOL cross_adapter_row_major;
    UINT raytracing_tier;
    /* Replaced while validations run: each takes it once, through d3d12_runtime_formats. */
    const struct d3d12_runtime_formats *formats;
};

struct d3d12_runtime_list_resource
{
    const D3D12_RESOURCE_DESC *desc;
    D3D12_HEAP_TYPE heap_type;
    BOOL committed;
    const void *heap;
    UINT64 heap_offset;
    UINT64 heap_size;
};

struct d3d12_runtime_resource
{
    D3D12_RESOURCE_DESC desc;
    BOOL castable;
};

struct d3d12_runtime_root_signature
{
    UINT parameter_count;
    BYTE parameter_types[D3D12_MAX_ROOT_COST];
    UINT parameter_constants[D3D12_MAX_ROOT_COST];
};

struct d3d12_runtime_signature_element
{
    const char *name;
    UINT index;
    UINT system_value;
    UINT component_type;
    UINT register_index;
    UINT mask;
    UINT stream;
    UINT min_precision;
};

struct d3d12_runtime_signature
{
    UINT count;
    const struct d3d12_runtime_signature_element *elements;
};

struct d3d12_runtime_stage
{
    BOOL present;
    struct d3d12_runtime_signature input, output, patch;
    UINT input_points;
    UINT output_points;
    UINT domain;
    /* D3D_TESSELLATOR_OUTPUT_PRIMITIVE of a hull shader, D3D_PRIMITIVE of the input of a geometry shader. */
    UINT primitive;
    /* The streams that a geometry shader declares, one bit each. */
    UINT streams;
};

struct d3d12_runtime_stages
{
    struct d3d12_runtime_stage vertex, hull, domain, geometry, pixel;
};

struct d3d12_format_info
{
    UINT block_width;
    UINT block_height;
    UINT block_bytes;
    UINT planes;
    UINT luma_bytes;
};

void d3d12_runtime_init(struct d3d12_runtime *runtime, const struct d3d12_runtime_callbacks *callbacks, void *context,
        HRESULT *removed_reason, UINT node_count);
BOOL d3d12_runtime_valid_node_mask(const struct d3d12_runtime *runtime, UINT mask);
BOOL d3d12_runtime_existing_nodes(const struct d3d12_runtime *runtime, UINT mask);
UINT d3d12_runtime_creation_node_mask(UINT mask);
void d3d12_runtime_remove_device(const struct d3d12_runtime *runtime, HRESULT reason);
BOOL d3d12_runtime_device_removed(const struct d3d12_runtime *runtime);

BOOL d3d12_runtime_valid_feature_level(D3D_FEATURE_LEVEL level);
HRESULT d3d12_runtime_feature_levels(D3D12_FEATURE_DATA_FEATURE_LEVELS *data, D3D_FEATURE_LEVEL device_level);

void d3d12_runtime_set_formats(struct d3d12_runtime *runtime, const struct d3d12_runtime_formats *formats);
const struct d3d12_runtime_formats *d3d12_runtime_formats(const struct d3d12_runtime *runtime);
BOOL d3d12_format_get_info(DXGI_FORMAT format, struct d3d12_format_info *info);
BOOL d3d12_runtime_known_format(DXGI_FORMAT format);
BOOL d3d12_runtime_format_allows(DXGI_FORMAT format, UINT support1);
#define D3D12_RUNTIME_FORMAT_CAPTURE 0x80000000u
HRESULT d3d12_runtime_format_support(D3D12_FEATURE_DATA_FORMAT_SUPPORT *data, BOOL refused, UINT support1,
        UINT support2, BOOL logic_op, BOOL tiled, BOOL feedback, UINT video);
HRESULT d3d12_runtime_multisample_levels(D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS *data, BOOL tiled,
        BOOL *query_driver);
DXGI_FORMAT d3d12_format_family(DXGI_FORMAT format);
BOOL d3d12_format_is_typeless(DXGI_FORMAT format);
BOOL d3d12_format_clears(DXGI_FORMAT resource, DXGI_FORMAT clear);
BOOL d3d12_format_is_depth(DXGI_FORMAT format);
BOOL d3d12_format_is_float(DXGI_FORMAT format);
BOOL d3d12_format_is_compressed(DXGI_FORMAT format);
BOOL d3d12_format_is_packed_video(DXGI_FORMAT format);
BOOL d3d12_format_is_planar_video(DXGI_FORMAT format);
BOOL d3d12_format_is_shader_view(DXGI_FORMAT format);
BOOL d3d12_format_is_srgb(DXGI_FORMAT format);
UINT16 d3d12_resource_mip_levels(const D3D12_RESOURCE_DESC *desc);
void d3d12_format_plane_layout(const struct d3d12_format_info *format, UINT plane, UINT64 *width, UINT *height,
        UINT *block_bytes, DXGI_FORMAT *plane_format);
HRESULT d3d12_runtime_validate_resource_desc(const D3D12_RESOURCE_DESC *desc);
HRESULT d3d12_runtime_check_resource_desc(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc);
HRESULT d3d12_runtime_validate_resource(const struct d3d12_runtime *runtime, D3D12_HEAP_TYPE heap_type,
        D3D12_HEAP_FLAGS heap_flags, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value);
void d3d12_runtime_copyable_footprints(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc,
        BOOL valid_mip_region, UINT first,
        UINT count, UINT64 base_offset,
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows, UINT64 *row_sizes, UINT64 *total);
UINT d3d12_resource_volume_slices(const D3D12_RESOURCE_DESC *desc, UINT mip);

HRESULT d3d12_runtime_validate_heap_properties(const struct d3d12_runtime *runtime, const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags);
HRESULT d3d12_runtime_check_heap(const struct d3d12_runtime *runtime, const D3D12_HEAP_DESC *desc, void **out);
HRESULT d3d12_runtime_check_committed_resource(const struct d3d12_runtime *runtime, const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state,
        const D3D12_CLEAR_VALUE *clear_value, void **out);
HRESULT d3d12_runtime_check_placed_resource(const struct d3d12_runtime *runtime, BOOL have_heap, D3D12_HEAP_TYPE heap_type,
        D3D12_HEAP_FLAGS heap_flags,
        const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value, void **out);
HRESULT d3d12_runtime_check_reserved_resource(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value, void **out);

UINT64 d3d12_resource_default_alignment(const D3D12_RESOURCE_DESC *desc);
HRESULT d3d12_runtime_check_placement(const D3D12_HEAP_DESC *heap_desc, UINT64 offset, const D3D12_RESOURCE_DESC *desc);
HRESULT d3d12_runtime_check_placement_size(const D3D12_HEAP_DESC *heap_desc, UINT64 offset, UINT64 size);
void d3d12_runtime_report_heap_desc(D3D12_HEAP_DESC *desc);

HRESULT d3d12_runtime_check_graphics_pipeline(const struct d3d12_runtime *runtime,
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, BOOL mesh, BOOL amplification);
HRESULT d3d12_runtime_check_compute_pipeline(const struct d3d12_runtime *runtime,
        const D3D12_COMPUTE_PIPELINE_STATE_DESC *desc);
BOOL d3d12_runtime_valid_input_layout(const struct d3d12_runtime *runtime, const D3D12_INPUT_LAYOUT_DESC *layout,
        const struct d3d12_runtime_signature *inputs, BOOL assembler);
BOOL d3d12_runtime_stages_link(const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, const struct d3d12_runtime_stages *stages);
UINT d3d12_runtime_format_bytes(DXGI_FORMAT format);
UINT d3d12_runtime_element_offset(const D3D12_INPUT_ELEMENT_DESC *element, UINT next);

HRESULT d3d12_runtime_check_query_heap(const struct d3d12_runtime *runtime, const D3D12_QUERY_HEAP_DESC *desc, void **out);
HRESULT d3d12_runtime_check_command_signature(const struct d3d12_runtime *runtime, const D3D12_COMMAND_SIGNATURE_DESC *desc,
        const struct d3d12_runtime_root_signature *root, void **out);

HRESULT d3d12_runtime_check_copy_buffer(const struct d3d12_runtime_list_resource *dst, UINT64 dst_offset,
        const struct d3d12_runtime_list_resource *src, UINT64 src_offset, UINT64 size);
HRESULT d3d12_runtime_check_copy_resource(const struct d3d12_runtime_list_resource *dst,
        const struct d3d12_runtime_list_resource *src);
HRESULT d3d12_runtime_check_copy_texture(const struct d3d12_runtime *runtime, const D3D12_TEXTURE_COPY_LOCATION *dst,
        const struct d3d12_runtime_list_resource *dst_resource, UINT x, UINT y, UINT z,
        const D3D12_TEXTURE_COPY_LOCATION *src, const struct d3d12_runtime_list_resource *src_resource,
        const D3D12_BOX **box, BOOL *empty);
HRESULT d3d12_runtime_check_resolve(const struct d3d12_runtime *runtime, const struct d3d12_runtime_list_resource *dst,
        UINT dst_index, UINT x, UINT y, const struct d3d12_runtime_list_resource *src, UINT src_index,
        const D3D12_RECT *rect, DXGI_FORMAT format, D3D12_RESOLVE_MODE mode);
HRESULT d3d12_runtime_check_execute_indirect(D3D12_COMMAND_LIST_TYPE type, const D3D12_COMMAND_SIGNATURE_DESC *signature,
        UINT max_count, const struct d3d12_runtime_list_resource *arguments, UINT64 offset,
        const struct d3d12_runtime_list_resource *count, UINT64 count_offset);
HRESULT d3d12_runtime_check_query(D3D12_COMMAND_LIST_TYPE list_type, const D3D12_QUERY_HEAP_DESC *heap,
        D3D12_QUERY_TYPE type, UINT index, BOOL begin);
HRESULT d3d12_runtime_check_resolve_query(D3D12_COMMAND_LIST_TYPE list_type, const D3D12_QUERY_HEAP_DESC *heap,
        D3D12_QUERY_TYPE type, UINT start, UINT count, const struct d3d12_runtime_list_resource *buffer, UINT64 offset);
HRESULT d3d12_runtime_check_predication(const struct d3d12_runtime_list_resource *buffer, UINT64 offset,
        D3D12_PREDICATION_OP operation);
HRESULT d3d12_runtime_check_discard(const struct d3d12_runtime_list_resource *resource,
        const D3D12_DISCARD_REGION *region);
HRESULT d3d12_runtime_check_barrier(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        const D3D12_RESOURCE_BARRIER *barrier, const struct d3d12_runtime_list_resource *first,
        const struct d3d12_runtime_list_resource *second);
HRESULT d3d12_runtime_check_set_heaps(UINT count, const D3D12_DESCRIPTOR_HEAP_DESC *const *heaps);

HRESULT d3d12_runtime_check_root_signature_blob(const struct d3d12_runtime *runtime, UINT node_mask, const void *bytecode,
        SIZE_T length, void **out);
BOOL d3d12_runtime_same_root_signature(const void *cached, const void *bytecode, SIZE_T length);
HRESULT d3d12_runtime_validate_root_signature(const struct d3d12_runtime *runtime, const D3D12_ROOT_SIGNATURE_DESC2 *desc);

HRESULT d3d12_runtime_check_descriptor_heap(const struct d3d12_runtime *runtime, const D3D12_DESCRIPTOR_HEAP_DESC *desc,
        void **out);

BOOL d3d12_runtime_check_srv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_SHADER_RESOURCE_VIEW_DESC *desc);
BOOL d3d12_runtime_check_uav(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const struct d3d12_runtime_resource *counter, const D3D12_UNORDERED_ACCESS_VIEW_DESC *desc);
BOOL d3d12_runtime_check_rtv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_RENDER_TARGET_VIEW_DESC *desc);
BOOL d3d12_runtime_check_dsv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_DEPTH_STENCIL_VIEW_DESC *desc);
BOOL d3d12_runtime_check_cbv(const struct d3d12_runtime *runtime, const D3D12_CONSTANT_BUFFER_VIEW_DESC *desc);
BOOL d3d12_runtime_check_sampler(const struct d3d12_runtime *runtime, const D3D12_SAMPLER_DESC *desc);

HRESULT d3d12_runtime_root_signature_feature(const D3D12_FEATURE_DATA_ROOT_SIGNATURE *data);
UINT d3d12_runtime_process_va_bits(UINT km_adapter, UINT resource_bits);
BOOL d3d12_runtime_isolated_mmu(UINT km_adapter);
HRESULT d3d12_runtime_session_types(const struct d3d12_runtime *runtime,
        const D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_TYPES *data);
HRESULT d3d12_runtime_queue_priority(D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY *data);
HRESULT d3d12_runtime_check_command_queue(const struct d3d12_runtime *runtime, const D3D12_COMMAND_QUEUE_DESC *desc,
        void **out);
HRESULT d3d12_runtime_check_command_allocator(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        void **out);
HRESULT d3d12_runtime_check_command_list(const struct d3d12_runtime *runtime, UINT node_mask, D3D12_COMMAND_LIST_TYPE type,
        BOOL have_allocator, D3D12_COMMAND_LIST_TYPE allocator_type, void **out);
HRESULT d3d12_runtime_check_command_list1(const struct d3d12_runtime *runtime, UINT node_mask,
        D3D12_COMMAND_LIST_TYPE type, void **out);

#ifdef __cplusplus
}
#endif
