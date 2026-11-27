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
};

struct d3d12_runtime
{
    const struct d3d12_runtime_callbacks *callbacks;
    void *context;
    HRESULT *removed_reason;
    UINT node_count;
};

void d3d12_runtime_init(struct d3d12_runtime *runtime, const struct d3d12_runtime_callbacks *callbacks, void *context,
        HRESULT *removed_reason, UINT node_count);
BOOL d3d12_runtime_valid_node_mask(const struct d3d12_runtime *runtime, UINT mask);
BOOL d3d12_runtime_existing_nodes(const struct d3d12_runtime *runtime, UINT mask);
void d3d12_runtime_remove_device(const struct d3d12_runtime *runtime, HRESULT reason);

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
