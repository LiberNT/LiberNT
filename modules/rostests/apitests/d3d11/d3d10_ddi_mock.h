/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared state for the mock D3D10/10.1 DDI software adapter DLL
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#pragma once

typedef struct MOCK_UMD_STATE
{
    BOOL advertise_10_1;
    BOOL zero_pipeline_caps;
    UINT open_adapter_calls;
    UINT open_adapter10_calls;
    UINT get_versions_calls;
    UINT get_caps_pipeline_calls;
    UINT get_caps_shader_calls;
    UINT calc_device_interface;
    UINT create_device_interface;
    UINT create_device_flags;
    UINT create_device_calls;
    UINT destroy_device_calls;
    UINT close_adapter_calls;
    UINT create_resource_calls;
    UINT destroy_resource_calls;
    UINT last_resource_width;
    UINT last_resource_height;
    DXGI_FORMAT last_resource_format;
    UINT last_resource_bind;
    UINT last_resource_misc;
    UINT create_rtv_calls;
    UINT destroy_rtv_calls;
    UINT create_srv_calls;
    UINT destroy_srv_calls;
    D3D10DDIRESOURCE_TYPE last_srv_dimension;
    UINT last_srv_first_element;
    UINT last_srv_num_elements;
    UINT last_srv_num_cubes;
    UINT create_dsv_calls;
    UINT destroy_dsv_calls;
    UINT create_blend_calls;
    UINT destroy_blend_calls;
    BOOL last_blend_alpha_to_cov;
    BOOL last_blend_enable0;
    BOOL last_blend_enable1;
    BOOL last_blend_independent;
    D3D10_DDI_BLEND last_blend_src;
    D3D10_DDI_BLEND last_blend_src1;
    UINT8 last_blend_mask0;
    UINT8 last_blend_mask1;
    UINT create_vs_calls;
    UINT create_gs_so_calls;
    UINT destroy_shader_calls;
    UINT last_so_entries;
    UINT last_so_stride;
    UINT create_layout_calls;
    UINT destroy_layout_calls;
    UINT create_query_calls;
    UINT destroy_query_calls;
    D3D10DDI_QUERY last_query_type;
    UINT query_begin_calls;
    UINT query_end_calls;
    UINT query_getdata_calls;
    UINT last_query_data_size;
    UINT set_rt_calls;
    UINT last_set_rt_count;
    UINT clear_rtv_calls;
    UINT clear_dsv_calls;
    UINT copy_resource_calls;
    UINT draw_calls;
    UINT flush_calls;
} MOCK_UMD_STATE;

typedef MOCK_UMD_STATE *(CDECL *PFN_MOCK_UMD_GET_STATE)(void);
