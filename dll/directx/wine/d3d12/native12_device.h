/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 device on a user-mode display driver, class declaration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include "native12_display.h"

class Native12DescriptorHeap;
class Native12PipelineState;

class Native12Device;
class Native12Resource;
class Native12CommandList;
struct Native12DredList;
struct Native12DredAllocation;

struct Native12BackgroundWork
{
    PFND3D12DDI_UMD_CALLBACK_METHOD callback;
    void *context;
    Native12Device *device;
    Native12BackgroundWork *next;
};

DWORD WINAPI Native12BackgroundWorker(void *parameter);

struct Native12CreationLayout
{
    D3D12_BARRIER_LAYOUT layout;
    UINT32 castable_format_count;
    const DXGI_FORMAT *castable_formats;
};

struct Native12Driver
{
    LUID luid = {};
    D3DKMT_HANDLE km_adapter = 0;
    LUID render_luid = {};
    HMODULE umd = NULL;
    D3D12DDI_ADAPTERFUNCS_0109 adapter_functions = {};
    D3D12DDI_HADAPTER driver_adapter = {};
    bool adapter_open = false;
    D3D_FEATURE_LEVEL feature_level = D3D_FEATURE_LEVEL_11_0;
    UINT ddi_build = NATIVE12_DDI_BUILD;
    SIZE_T device_size = 0;

    HRESULT Open(IDXGIAdapter *selected_adapter, D3D_FEATURE_LEVEL minimum_level, BOOL *driver_found);
    void CloseAdapter();
    void Close();
    HRESULT QueryCaps(D3D12DDICAPS_TYPE, void *, void *, UINT);
};

class Native12Device final : public ID3D12Device14, public ID3D12DeviceRemovedExtendedData2,
        public ID3D12DeviceConfiguration1, public ID3D12VideoDevice3, public Native12Allocation,
        public Native12Driver
{
public:
    LONG references = 1;
    Native12Device *next = NULL;
    bool listed = false;
    SRWLOCK queue_lock = SRWLOCK_INIT;
    SRWLOCK dsv_lock = SRWLOCK_INIT;
    SRWLOCK root_signature_lock = SRWLOCK_INIT;
    class Native12RootSignature *root_signatures = NULL;
    Native12DescriptorHeap *dsv_heaps = NULL;
    void SetDsvFormat(SIZE_T descriptor, DXGI_FORMAT format);
    DXGI_FORMAT GetDsvFormat(SIZE_T descriptor);
    class Native12CommandQueue *queues = NULL;
    IDXGIAdapter *adapter = NULL;
    D3DKMT_HANDLE km_device = 0;
    HANDLE runtime_device = NULL;
    HMODULE runtime = NULL;
    HRESULT (WINAPI *destroy_callbacks)(HANDLE) = NULL;
    HRESULT (WINAPI *release_resource)(HANDLE, HANDLE) = NULL;
    HRESULT (WINAPI *register_resource)(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS, const void *, UINT) = NULL;
    HRESULT (WINAPI *get_resource_handles)(HANDLE, HANDLE, D3DKMT_HANDLE *, D3DKMT_HANDLE *) = NULL;
    HRESULT (WINAPI *adopt_resource)(HANDLE, HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE) = NULL;
    HRESULT (WINAPI *open_sync_from_nt_handle)(HANDLE, HANDLE, D3DKMT_HANDLE *, PVOID *, D3DGPU_VIRTUAL_ADDRESS *) = NULL;
    D3D12DDI_HDEVICE driver_device = {};
    bool driver_created = false;
    D3DDDI_DEVICECALLBACKS kernel_callbacks = {};
    D3DDDI_DEVICECALLBACKS driver_callbacks = {};
    D3DDDI_DEVICECALLBACKS traced_callbacks = {};
    NATIVE12_CORE_CALLBACKS core_callbacks = {};
    NATIVE12_DEVICE_FUNCS functions = {};
    NATIVE12_QUEUE_FUNCS queue_functions = {};
    NATIVE12_LIST_FUNCS list_functions = {};
    NATIVE12_LIST_FUNCS *list_tables = NULL;
    UINT list_table_count = 0;
    HRESULT FillListTables(SIZE_T list_table_size);
    const NATIVE12_LIST_FUNCS *FindListTable(HANDLE table);
    D3DDDICB_CREATEPAGINGQUEUE paging_queue = {};
    D3D12DDI_D3D12_OPTIONS_DATA_0089 options = {};
    UINT shader_cache_disabled_kinds = 0;
    D3D12DDI_OPTIONS_DATA_0090 relaxed_casting = {};
    D3D12DDI_SHADER_CAPS_0084 shader_caps = {};
    D3D12DDI_ARCHITECTURE_INFO_DATA architecture = {};
    D3D12DDI_MEMORY_ARCHITECTURE_CAPS_0041 memory = {};
    D3D12DDI_OPTIONS_DATA_0098 gpu_upload = {};
    SRWLOCK video_lock = SRWLOCK_INIT;
    bool video_checked = false;
    UINT video_version = 0;
    D3D12DDI_DEVICE_FUNCS_VIDEO_0082_0 video_functions = {};
    D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 video_queue_functions = {};
    D3D12DDI_COMMAND_LIST_FUNCS_VIDEO_DECODE_0094 decode_list_functions = {};
    D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 process_queue_functions = {};
    D3D12DDI_COMMAND_LIST_FUNCS_VIDEO_PROCESS_0094 process_list_functions = {};
    D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 encode_queue_functions = {};
    D3D12DDI_COMMAND_LIST_FUNCS_VIDEO_ENCODE_0094 encode_list_functions = {};
    D3D12DDI_VIDEO_FEATURE_AREA_SUPPORT_DATA_0053 video_areas = {};
    SRWLOCK background_lock = SRWLOCK_INIT;
    bool background_supported = false;
    bool background_disabled = false;
    LONG background_running = 0;
    struct Native12BackgroundWork *background_deferred = NULL;
    HANDLE background_events[16] = {};
    HRESULT QueueBackground(struct Native12BackgroundWork *work);
    void BackgroundDone();
    HRESULT CreateCommittedResourceRegion(const D3D12_HEAP_PROPERTIES *properties, D3D12_HEAP_FLAGS flags,
            const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value,
            const D3D12_MIP_REGION *mip_region, REFIID iid, void **out,
            const Native12CreationLayout *layout = NULL);
    HRESULT CreatePlacedResourceRegion(ID3D12Heap *heap, UINT64 offset, const D3D12_RESOURCE_DESC *desc,
            D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value, const D3D12_MIP_REGION *mip_region,
            REFIID iid, void **out,
            const Native12CreationLayout *layout = NULL);
    HRESULT CreateReservedResourceRegion(const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES initial_state,
            const D3D12_CLEAR_VALUE *clear_value, REFIID iid, void **out, const Native12CreationLayout *layout);
    D3D12_RESOURCE_ALLOCATION_INFO *GetResourceAllocationInfoRegion(D3D12_RESOURCE_ALLOCATION_INFO *out, UINT count,
            const D3D12_RESOURCE_DESC *descs, const D3D12_MIP_REGION *mip_region);
    D3D12_SAMPLER_FEEDBACK_TIER SamplerFeedbackTier() const;
    bool EnsureVideo();
    bool EnsureVideoProcess();
    bool EnsureVideoEncode();
    bool EnsureVideoEncoder();
    HRESULT CheckVideoEncoder(D3D12_FEATURE_VIDEO feature, void *data, UINT size);
    HRESULT CheckMotionEstimator(D3D12_FEATURE_DATA_VIDEO_MOTION_ESTIMATOR *caps);
    HRESULT ValidateMotionEstimator(const D3D12_VIDEO_MOTION_ESTIMATOR_DESC *desc, BOOL protected_session);
    HRESULT CheckVideoProcessSupport(D3D12_FEATURE_DATA_VIDEO_PROCESS_SUPPORT *caps);
    HRESULT ValidateVideoProcessor(UINT node_mask, const D3D12_VIDEO_PROCESS_OUTPUT_STREAM_DESC *output,
            UINT count, const D3D12_VIDEO_PROCESS_INPUT_STREAM_DESC *inputs, BOOL protected_session);
    HRESULT QueryVideoCaps(D3D12DDICAPS_TYPE_VIDEO_0020 type, void *data, UINT size);
    D3D12DDI_GPUVA_CAPS_0004 gpuva = {};
    UINT highest_shader_model = D3D_SHADER_MODEL_5_1;
    HRESULT removed_reason = S_OK;
    struct CreationError
    {
        CreationError *next;
        DWORD thread;
        HRESULT error;
    };
    CreationError *creation_errors = NULL;
    SRWLOCK creation_lock = SRWLOCK_INIT;
    void BeginCreation(CreationError *creation);
    HRESULT EndCreation(CreationError *creation);
    void ReportError(HRESULT hr);
    D3D12_COMMAND_LIST_SUPPORT_FLAGS ImmediateWriteLists() const;
    struct d3d12_runtime validation = {};
    struct d3d12_runtime_formats initial_formats = {};
    struct d3d12_runtime_formats video_formats = {};
    D3D12_DRED_ENABLEMENT dred_auto_breadcrumbs = D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED;
    D3D12_DRED_ENABLEMENT dred_page_fault = D3D12_DRED_ENABLEMENT_SYSTEM_CONTROLLED;
    SRWLOCK dred_lock = SRWLOCK_INIT;
    Native12DredList *dred_lists = NULL;
    Native12DredAllocation *dred_live = NULL, *dred_freed = NULL;
    UINT dred_freed_count = 0;
    void *dred_crumb_arena = NULL, *dred_fault_arena = NULL;
    const D3D12_AUTO_BREADCRUMB_NODE1 *dred_crumb_head = NULL;
    D3D12_DRED_PAGE_FAULT_OUTPUT2 dred_fault = {};
    bool dred_crumbs_done = false, dred_fault_done = false;
    void DredExecuted(Native12DredList *record, ID3D12CommandQueue *queue);
    void DredForget(Native12DredList *record);
    void DredListDestroyed(Native12CommandList *list);
    void DredTrack(Native12Resource *resource);
    void DredUntrack(Native12Resource *resource);
    HRESULT DredBreadcrumbs(const D3D12_AUTO_BREADCRUMB_NODE1 **head);
    HRESULT DredPageFault(D3D12_DRED_PAGE_FAULT_OUTPUT2 *output);
    UINT configuration_flags = 0;
    LONG64 resource_sequence = 0;
    NATIVE12_DISPLAY_LIST display_requests = {};
    LONG64 list_sequence = 0;
    Native12PrivateData private_data;

    explicit Native12Device(const Native12Driver &opened);
    ~Native12Device();
    HRESULT Initialize(IDXGIAdapter *selected_adapter);
    HRESULT GetFormatSupport(D3D12_FEATURE_DATA_FORMAT_SUPPORT *caps, UINT video);
    void FillFormatSupport(struct d3d12_runtime_formats *formats);
    HRESULT ValidateCreationLayout(const D3D12_RESOURCE_DESC *desc, D3D12_BARRIER_LAYOUT layout, UINT32 castable_count,
            const DXGI_FORMAT *castable_formats);
    bool ValidNodeMask(UINT mask)
    {
        return d3d12_runtime_valid_node_mask(&validation, mask);
    }
    bool ExistingNodes(UINT mask)
    {
        return d3d12_runtime_existing_nodes(&validation, mask);
    }
    bool EnhancedBarriersSupported() const
    {
        return ddi_build >= D3D12DDI_BUILD_VERSION_0094 && options.EnhancedBarriersSupported;
    }
    HRESULT QueryFeature106(D3D12DDICAPS_TYPE type, void *data, UINT size, BOOL *supported);
    HRESULT QueryPlacedResourceSupport(D3D12_FEATURE_DATA_PLACED_RESOURCE_SUPPORT_INFO *caps);
    HRESULT WaitForPaging(UINT64 fence_value);
    static Native12Device *FromRuntime(HANDLE);
    static Native12Device *FromKernelHandle(HANDLE);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override;
    HRESULT STDMETHODCALLTYPE SetName(const WCHAR *) override;
    UINT STDMETHODCALLTYPE GetNodeCount() override;
    HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator *,
            ID3D12PipelineState *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE, void *, UINT) override;
    HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC *, REFIID, void **) override;
    UINT STDMETHODCALLTYPE GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE) override;
    HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT, const void *, SIZE_T, REFIID, void **) override;
    void STDMETHODCALLTYPE CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC *,
            D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateShaderResourceView(ID3D12Resource *, const D3D12_SHADER_RESOURCE_VIEW_DESC *,
            D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D12Resource *, ID3D12Resource *,
            const D3D12_UNORDERED_ACCESS_VIEW_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateRenderTargetView(ID3D12Resource *, const D3D12_RENDER_TARGET_VIEW_DESC *,
            D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateDepthStencilView(ID3D12Resource *, const D3D12_DEPTH_STENCIL_VIEW_DESC *,
            D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateSampler(const D3D12_SAMPLER_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CopyDescriptors(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, UINT,
            const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, D3D12_DESCRIPTOR_HEAP_TYPE) override;
    void STDMETHODCALLTYPE CopyDescriptorsSimple(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE,
            const D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE) override;
    D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE GetResourceAllocationInfo(D3D12_RESOURCE_ALLOCATION_INFO *,
            UINT, UINT, const D3D12_RESOURCE_DESC *) override;
    D3D12_HEAP_PROPERTIES *STDMETHODCALLTYPE GetCustomHeapProperties(D3D12_HEAP_PROPERTIES *, UINT,
            D3D12_HEAP_TYPE) override;
    HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
            const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateHeap(const D3D12_HEAP_DESC *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreatePlacedResource(ID3D12Heap *, UINT64, const D3D12_RESOURCE_DESC *,
            D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateReservedResource(const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES,
            const D3D12_CLEAR_VALUE *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateSharedHandle(ID3D12DeviceChild *, const SECURITY_ATTRIBUTES *, DWORD,
            const WCHAR *, HANDLE *) override;
    HRESULT STDMETHODCALLTYPE OpenSharedHandle(HANDLE, REFIID, void **) override;
    HRESULT OpenSharedFence(HANDLE handle, REFIID iid, void **out);
    HRESULT STDMETHODCALLTYPE OpenSharedHandleByName(const WCHAR *, DWORD, HANDLE *) override;
    HRESULT STDMETHODCALLTYPE MakeResident(UINT, ID3D12Pageable *const *) override;
    HRESULT STDMETHODCALLTYPE Evict(UINT, ID3D12Pageable *const *) override;
    HRESULT STDMETHODCALLTYPE CreateFence(UINT64, D3D12_FENCE_FLAGS, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override;
    void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC *, UINT, UINT, UINT64,
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT *, UINT *, UINT64 *, UINT64 *) override;
    HRESULT STDMETHODCALLTYPE CreateQueryHeap(const D3D12_QUERY_HEAP_DESC *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE SetStablePowerState(BOOL) override;
    HRESULT STDMETHODCALLTYPE CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC *, ID3D12RootSignature *,
            REFIID, void **) override;
    void STDMETHODCALLTYPE GetResourceTiling(ID3D12Resource *, UINT *, D3D12_PACKED_MIP_INFO *, D3D12_TILE_SHAPE *,
            UINT *, UINT, D3D12_SUBRESOURCE_TILING *) override;
    LUID *STDMETHODCALLTYPE GetAdapterLuid(LUID *) override;
    HRESULT STDMETHODCALLTYPE CreatePipelineLibrary(const void *, SIZE_T, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE SetEventOnMultipleFenceCompletion(ID3D12Fence *const *, const UINT64 *, UINT,
            D3D12_MULTIPLE_FENCE_WAIT_FLAGS, HANDLE) override;
    HRESULT STDMETHODCALLTYPE SetResidencyPriority(UINT, ID3D12Pageable *const *,
            const D3D12_RESIDENCY_PRIORITY *) override;
    HRESULT STDMETHODCALLTYPE CreatePipelineState(const D3D12_PIPELINE_STATE_STREAM_DESC *, REFIID, void **) override;
    HRESULT InitializePipelineState(Native12PipelineState *pipeline, const D3D12_PIPELINE_STATE_STREAM_DESC *desc);
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE_VIDEO feature, void *data, UINT size) override;
    HRESULT STDMETHODCALLTYPE CreateVideoDecoder(const D3D12_VIDEO_DECODER_DESC *desc, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoDecoderHeap(const D3D12_VIDEO_DECODER_HEAP_DESC *desc, REFIID iid,
            void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessor(UINT node_mask, const D3D12_VIDEO_PROCESS_OUTPUT_STREAM_DESC *output,
            UINT input_count, const D3D12_VIDEO_PROCESS_INPUT_STREAM_DESC *inputs, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoMotionEstimator(const D3D12_VIDEO_MOTION_ESTIMATOR_DESC *desc,
            ID3D12ProtectedResourceSession *session, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoMotionVectorHeap(const D3D12_VIDEO_MOTION_VECTOR_HEAP_DESC *desc,
            ID3D12ProtectedResourceSession *session, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoDecoder1(const D3D12_VIDEO_DECODER_DESC *desc,
            ID3D12ProtectedResourceSession *session, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoDecoderHeap1(const D3D12_VIDEO_DECODER_HEAP_DESC *desc,
            ID3D12ProtectedResourceSession *session, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessor1(UINT node_mask, const D3D12_VIDEO_PROCESS_OUTPUT_STREAM_DESC *output,
            UINT input_count, const D3D12_VIDEO_PROCESS_INPUT_STREAM_DESC *inputs,
            ID3D12ProtectedResourceSession *session, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoExtensionCommand(const D3D12_VIDEO_EXTENSION_COMMAND_DESC *desc,
            const void *parameters, SIZE_T size, ID3D12ProtectedResourceSession *session, REFIID iid,
            void **out) override;
    HRESULT STDMETHODCALLTYPE ExecuteExtensionCommand(ID3D12VideoExtensionCommand *command, const void *parameters,
            SIZE_T size, void *output, SIZE_T output_size) override;
    HRESULT STDMETHODCALLTYPE CreateVideoEncoder(const D3D12_VIDEO_ENCODER_DESC *desc, REFIID iid, void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoEncoderHeap(const D3D12_VIDEO_ENCODER_HEAP_DESC *desc, REFIID iid,
            void **out) override;
    HRESULT STDMETHODCALLTYPE OpenExistingHeapFromAddress(const void *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE OpenExistingHeapFromFileMapping(HANDLE, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE EnqueueMakeResident(D3D12_RESIDENCY_FLAGS, UINT, ID3D12Pageable *const *,
            ID3D12Fence *, UINT64) override;
    HRESULT STDMETHODCALLTYPE CreateCommandList1(UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateProtectedResourceSession(const D3D12_PROTECTED_RESOURCE_SESSION_DESC *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateCommittedResource1(const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
            const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *,
            ID3D12ProtectedResourceSession *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateHeap1(const D3D12_HEAP_DESC *, ID3D12ProtectedResourceSession *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateReservedResource1(const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES,
            const D3D12_CLEAR_VALUE *, ID3D12ProtectedResourceSession *, REFIID, void **) override;
    D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE GetResourceAllocationInfo1(D3D12_RESOURCE_ALLOCATION_INFO *,
            UINT, UINT, const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_ALLOCATION_INFO1 *) override;
    HRESULT STDMETHODCALLTYPE CreateLifetimeTracker(ID3D12LifetimeOwner *, REFIID, void **) override;
    void STDMETHODCALLTYPE RemoveDevice() override;
    HRESULT STDMETHODCALLTYPE EnumerateMetaCommands(UINT *, D3D12_META_COMMAND_DESC *) override;
    HRESULT STDMETHODCALLTYPE EnumerateMetaCommandParameters(REFGUID, D3D12_META_COMMAND_PARAMETER_STAGE, UINT *,
            UINT *, D3D12_META_COMMAND_PARAMETER_DESC *) override;
    HRESULT STDMETHODCALLTYPE CreateMetaCommand(REFGUID, UINT, const void *, SIZE_T, REFIID, void **) override;
    HRESULT CreateStateObjectFrom(const D3D12_STATE_OBJECT_DESC *desc, ID3D12StateObject *grown_from, REFIID iid,
            void **out);
    HRESULT STDMETHODCALLTYPE CreateStateObject(const D3D12_STATE_OBJECT_DESC *, REFIID, void **) override;
    void STDMETHODCALLTYPE GetRaytracingAccelerationStructurePrebuildInfo(
            const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS *,
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO *) override;
    D3D12_DRIVER_MATCHING_IDENTIFIER_STATUS STDMETHODCALLTYPE CheckDriverMatchingIdentifier(D3D12_SERIALIZED_DATA_TYPE,
            const D3D12_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER *) override;
    HRESULT STDMETHODCALLTYPE SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE, D3D12_MEASUREMENTS_ACTION,
            HANDLE, BOOL *) override;
    HRESULT STDMETHODCALLTYPE AddToStateObject(const D3D12_STATE_OBJECT_DESC *, ID3D12StateObject *, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE CreateProtectedResourceSession1(const D3D12_PROTECTED_RESOURCE_SESSION_DESC1 *, REFIID,
            void **) override;
    D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE GetResourceAllocationInfo2(D3D12_RESOURCE_ALLOCATION_INFO *,
            UINT, UINT, const D3D12_RESOURCE_DESC1 *, D3D12_RESOURCE_ALLOCATION_INFO1 *) override;
    HRESULT STDMETHODCALLTYPE CreateCommittedResource2(const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
            const D3D12_RESOURCE_DESC1 *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *,
            ID3D12ProtectedResourceSession *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreatePlacedResource1(ID3D12Heap *, UINT64, const D3D12_RESOURCE_DESC1 *,
            D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **) override;
    void STDMETHODCALLTYPE CreateSamplerFeedbackUnorderedAccessView(ID3D12Resource *, ID3D12Resource *,
            D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE GetCopyableFootprints1(const D3D12_RESOURCE_DESC1 *, UINT, UINT, UINT64,
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT *, UINT *, UINT64 *, UINT64 *) override;
    HRESULT STDMETHODCALLTYPE CreateShaderCacheSession(const D3D12_SHADER_CACHE_SESSION_DESC *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE ShaderCacheControl(D3D12_SHADER_CACHE_KIND_FLAGS, D3D12_SHADER_CACHE_CONTROL_FLAGS) override;
    HRESULT STDMETHODCALLTYPE CreateCommandQueue1(const D3D12_COMMAND_QUEUE_DESC *, REFIID, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateCommittedResource3(const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
            const D3D12_RESOURCE_DESC1 *, D3D12_BARRIER_LAYOUT, const D3D12_CLEAR_VALUE *,
            ID3D12ProtectedResourceSession *, UINT32, DXGI_FORMAT *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreatePlacedResource2(ID3D12Heap *, UINT64, const D3D12_RESOURCE_DESC1 *,
            D3D12_BARRIER_LAYOUT, const D3D12_CLEAR_VALUE *, UINT32, DXGI_FORMAT *, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateReservedResource2(const D3D12_RESOURCE_DESC *, D3D12_BARRIER_LAYOUT,
            const D3D12_CLEAR_VALUE *, ID3D12ProtectedResourceSession *, UINT32, DXGI_FORMAT *, REFIID,
            void **) override;
    void STDMETHODCALLTYPE CreateSampler2(const D3D12_SAMPLER_DESC2 *, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE GetResourceAllocationInfo3(D3D12_RESOURCE_ALLOCATION_INFO *,
            UINT, UINT, const D3D12_RESOURCE_DESC1 *, const UINT32 *, const DXGI_FORMAT *const *,
            D3D12_RESOURCE_ALLOCATION_INFO1 *) override;
    HRESULT STDMETHODCALLTYPE OpenExistingHeapFromAddress1(const void *, SIZE_T, REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE CreateRootSignatureFromSubobjectInLibrary(UINT, const void *, SIZE_T, LPCWSTR, REFIID,
            void **) override;
    HRESULT STDMETHODCALLTYPE GetAutoBreadcrumbsOutput(D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT *) override;
    HRESULT STDMETHODCALLTYPE GetPageFaultAllocationOutput(D3D12_DRED_PAGE_FAULT_OUTPUT *) override;
    HRESULT STDMETHODCALLTYPE GetAutoBreadcrumbsOutput1(D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 *) override;
    HRESULT STDMETHODCALLTYPE GetPageFaultAllocationOutput1(D3D12_DRED_PAGE_FAULT_OUTPUT1 *) override;
    HRESULT STDMETHODCALLTYPE GetPageFaultAllocationOutput2(D3D12_DRED_PAGE_FAULT_OUTPUT2 *) override;
    D3D12_DRED_DEVICE_STATE STDMETHODCALLTYPE GetDeviceState() override;
    D3D12_DEVICE_CONFIGURATION_DESC *STDMETHODCALLTYPE GetDesc(D3D12_DEVICE_CONFIGURATION_DESC *desc) override;
    HRESULT STDMETHODCALLTYPE GetEnabledExperimentalFeatures(GUID *guids, UINT count) override;
    HRESULT STDMETHODCALLTYPE SerializeVersionedRootSignature(const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *desc,
            ID3DBlob **blob, ID3DBlob **error) override;
    HRESULT STDMETHODCALLTYPE CreateVersionedRootSignatureDeserializer(const void *data, SIZE_T size, REFIID iid,
            void **out) override;
    HRESULT STDMETHODCALLTYPE CreateVersionedRootSignatureDeserializerFromSubobjectInLibrary(const void *blob,
            SIZE_T size, LPCWSTR name, REFIID iid, void **out) override;
    HRESULT RefreshRemovedReason();
    HRESULT DredStatus(D3D12_DRED_ENABLEMENT enablement);
};

Native12Device *Native12QueueDevice(HANDLE queue);
void Native12QueueAddContext(HANDLE queue, HANDLE context, UINT node);
void Native12QueueRemoveContext(HANDLE queue, HANDLE context);
void Native12SetCommandListErrorObject(HANDLE list, HRESULT hr);
void Native12SetCommandListTableObject(HANDLE list, HANDLE table);
