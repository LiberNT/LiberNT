/*
 * Copyright 2008 Henri Verbeet for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef __WINE_DXGI_PRIVATE_H
#define __WINE_DXGI_PRIVATE_H

#include "wine/debug.h"
#include "wine/list.h"

#include <assert.h>
#include <stdbool.h>

#define COBJMACROS
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "objbase.h"
#include "winnls.h"

#include "dxgi1_6.h"
#include "d3d10_1.h"
#include "d3d12.h"
#ifdef DXGI_INIT_GUID
#include "initguid.h"
#endif
struct wined3d_resource;
struct wined3d_texture;
#include "wine/winedxgi.h"
#ifdef __LIBERNT__
#include "libernt/dxgi_dcomp.h"
#endif

enum dxgi_frame_latency
{
    DXGI_FRAME_LATENCY_DEFAULT = 3,
    DXGI_FRAME_LATENCY_MAX     = 16,
};

/* Layered device */
enum dxgi_device_layer_id
{
    DXGI_DEVICE_LAYER_DEBUG1        = 0x8,
    DXGI_DEVICE_LAYER_THREAD_SAFE   = 0x10,
    DXGI_DEVICE_LAYER_DEBUG2        = 0x20,
    DXGI_DEVICE_LAYER_SWITCH_TO_REF = 0x30,
    DXGI_DEVICE_LAYER_D3D10_DEVICE  = 0xffffffff,
};

struct layer_get_size_args
{
    DWORD unknown0;
    DWORD unknown1;
    DWORD *unknown2;
    DWORD *unknown3;
    IDXGIAdapter *adapter;
    WORD interface_major;
    WORD interface_minor;
    WORD version_build;
    WORD version_revision;
};

struct dxgi_device_layer
{
    enum dxgi_device_layer_id id;
    HRESULT (WINAPI *init)(enum dxgi_device_layer_id id, DWORD *count, DWORD *values);
    UINT (WINAPI *get_size)(enum dxgi_device_layer_id id, struct layer_get_size_args *args, DWORD unknown0);
    HRESULT (WINAPI *create)(enum dxgi_device_layer_id id, void **layer_base, DWORD unknown0,
            void *device_object, REFIID riid, void **device_layer);
};

const char *debug_dxgi_format(DXGI_FORMAT format);
const char *debug_dxgi_mode(const DXGI_MODE_DESC *desc);
const char *debug_dxgi_mode1(const DXGI_MODE_DESC1 *desc);
void dump_feature_levels(const D3D_FEATURE_LEVEL *feature_levels, unsigned int level_count);
HRESULT dxgi_get_output_from_window(IWineDXGIFactory *factory, HWND window, IDXGIOutput **dxgi_output);

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
struct dxgi_private_store
{
    struct list entries;
};

void dxgi_lock(void);
void dxgi_unlock(void);
void dxgi_private_store_init(struct dxgi_private_store *store);
void dxgi_private_store_cleanup(struct dxgi_private_store *store);
HRESULT dxgi_get_private_data(struct dxgi_private_store *store,
        REFGUID guid, UINT *data_size, void *data);
HRESULT dxgi_set_private_data(struct dxgi_private_store *store,
        REFGUID guid, UINT data_size, const void *data);
HRESULT dxgi_set_private_data_interface(struct dxgi_private_store *store,
        REFGUID guid, const IUnknown *object);
#else
#define dxgi_private_store wined3d_private_store
#define dxgi_private_store_init wined3d_private_store_init
#define dxgi_private_store_cleanup wined3d_private_store_cleanup

DXGI_FORMAT dxgi_format_from_wined3dformat(enum wined3d_format_id format);
enum wined3d_format_id wined3dformat_from_dxgi_format(DXGI_FORMAT format);
void dxgi_sample_desc_from_wined3d(DXGI_SAMPLE_DESC *desc,
        enum wined3d_multisample_type wined3d_type, unsigned int wined3d_quality);
void wined3d_sample_desc_from_dxgi(enum wined3d_multisample_type *wined3d_type,
        unsigned int *wined3d_quality, const DXGI_SAMPLE_DESC *dxgi_desc);
void wined3d_display_mode_from_dxgi(struct wined3d_display_mode *wined3d_mode,
        const DXGI_MODE_DESC *mode);
void wined3d_display_mode_from_dxgi1(struct wined3d_display_mode *wined3d_mode,
        const DXGI_MODE_DESC1 *mode);
DXGI_USAGE dxgi_usage_from_wined3d_bind_flags(unsigned int wined3d_bind_flags);
unsigned int wined3d_bind_flags_from_dxgi_usage(DXGI_USAGE usage);
unsigned int dxgi_swapchain_flags_from_wined3d(unsigned int wined3d_flags);
unsigned int wined3d_swapchain_flags_from_dxgi(unsigned int flags);
HRESULT wined3d_swapchain_desc_from_dxgi(struct wined3d_swapchain_desc *wined3d_desc,
        IDXGIOutput *dxgi_containing_output, HWND window, const DXGI_SWAP_CHAIN_DESC1 *dxgi_desc,
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *dxgi_fullscreen_desc);

HRESULT dxgi_get_private_data(struct wined3d_private_store *store,
        REFGUID guid, UINT *data_size, void *data);
HRESULT dxgi_set_private_data(struct wined3d_private_store *store,
        REFGUID guid, UINT data_size, const void *data);
HRESULT dxgi_set_private_data_interface(struct wined3d_private_store *store,
        REFGUID guid, const IUnknown *object);
#endif

#ifdef __LIBERNT__
struct dxgi_window_association
{
    HWND window;
    UINT flags;
};
#endif

#define DXGI_SHARED_RESOURCE_UNKNOWN ((HRESULT)0x88760873)
/* GetCreationFlags() of a factory made by CreateDXGIFactory(). */
#define DXGI_FACTORY_LEGACY 0x40000000

struct dxgi_status_entry;

struct dxgi_status_list
{
    SRWLOCK lock;
    struct dxgi_status_entry *entries;
    UINT size;
};

struct dxgi_display_watch
{
    struct dxgi_status_list *list;
    void *handle;
    LONG started;
    LONG known;
    LONG state;
};

void dxgi_status_list_init(struct dxgi_status_list *list);
void dxgi_status_list_cleanup(struct dxgi_status_list *list);
void dxgi_status_list_notify(struct dxgi_status_list *list);
HRESULT dxgi_status_list_add_event(struct dxgi_status_list *list, HANDLE event, BOOL notify, DWORD *cookie);
HRESULT dxgi_status_list_add_window(struct dxgi_status_list *list, HWND window, UINT message, DWORD *cookie);
BOOL dxgi_status_list_remove(struct dxgi_status_list *list, DWORD cookie);
HRESULT dxgi_status_watch_adapters(struct dxgi_status_list *list, void **watch);
HRESULT dxgi_status_watch_display(struct dxgi_status_list *list, struct dxgi_display_watch *watch);
void dxgi_status_stop(void *adapters, struct dxgi_display_watch *display);

struct dxgi_factory
{
    IWineDXGIFactory IWineDXGIFactory_iface;
    LONG refcount;
    struct dxgi_private_store private_store;
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    struct wined3d *wined3d;
#endif
    BOOL extended;
#ifdef __LIBERNT__
    IDXGIFactoryMedia IDXGIFactoryMedia_iface;
    BOOL software;
    BOOL null_driver;
    struct dxgi_window_association *associations;
    SIZE_T association_count, association_size;
    LUID first_adapter_luid;
    BOOL first_adapter_known;
    BOOL driver_call;
    UINT creation_flags;
    ULONG display_uniqueness;
    ULONG adapter_uniqueness;
    struct dxgi_status_list adapters_changed;
    struct dxgi_status_list occlusion;
    struct dxgi_status_list stereo;
    void *adapters_watch;
    struct dxgi_display_watch display_watch;
#endif
    HWND device_window;
};

void dxgi_factory_lock(const struct dxgi_factory *factory);
void dxgi_factory_unlock(const struct dxgi_factory *factory);

HRESULT dxgi_factory_create(REFIID riid, void **factory, BOOL extended, UINT flags);
HWND dxgi_factory_get_device_window(struct dxgi_factory *factory);
struct dxgi_factory *unsafe_impl_from_IDXGIFactory(IDXGIFactory *iface);

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
/* IDXGIDevice */
struct dxgi_device
{
    IWineDXGIDevice IWineDXGIDevice_iface;
    IWineDXGISwapChainFactory IWineDXGISwapChainFactory_iface;
    IUnknown *child_layer;
    LONG refcount;
    struct dxgi_private_store private_store;
    struct wined3d_device *wined3d_device;
    struct wined3d_swapchain *implicit_swapchain;
    IWineDXGIAdapter *adapter;
    UINT max_frame_latency;
    UINT creation_flags;
#ifdef __LIBERNT__
    INT gpu_thread_priority;
#endif
};

HRESULT dxgi_device_init(struct dxgi_device *device, struct dxgi_device_layer *layer,
        IDXGIFactory *factory, IDXGIAdapter *adapter, UINT flags,
        const D3D_FEATURE_LEVEL *feature_levels, unsigned int level_count);
#endif

/* IDXGIOutput */
struct dxgi_output_gamma
{
    DXGI_GAMMA_CONTROL control;
    UINT kmt_adapter;
    UINT kmt_device;
    UINT source_id;
};

struct dxgi_output
{
    IDXGIOutput6 IDXGIOutput6_iface;
    LONG refcount;
#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    WCHAR device_name[CCHDEVICENAME];
    LONG owned;
    struct dxgi_output_gamma *gamma;
    DXGI_OUTPUT_DESC attached_desc;
#else
    struct wined3d_output *wined3d_output;
#endif
    struct dxgi_private_store private_store;
    struct dxgi_adapter *adapter;
};

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
HRESULT dxgi_output_create_wddm(struct dxgi_adapter *adapter, const WCHAR *device_name,
        struct dxgi_output **output);
#else
HRESULT dxgi_output_create(struct dxgi_adapter *adapter, unsigned int output_idx,
        struct dxgi_output **output);
#endif
#ifdef __LIBERNT__
HRESULT dxgi_output_duplication_create(IDXGIOutput *output, IUnknown *device,
        IDXGIOutputDuplication **duplication);
#endif
struct dxgi_output *unsafe_impl_from_IDXGIOutput(IDXGIOutput *iface);

/* IDXGIAdapter */
#ifdef __LIBERNT__
struct dxgi_adapter_output
{
    WCHAR device_name[CCHDEVICENAME];
    BOOL enumerated;
};
#endif

struct dxgi_adapter
{
    IWineDXGIAdapter IWineDXGIAdapter_iface;
    LONG refcount;
#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
    struct wined3d_adapter *wined3d_adapter;
#endif
    struct dxgi_private_store private_store;
    UINT ordinal;
    struct dxgi_factory *factory;
#ifdef __LIBERNT__
    LUID wddm_luid;
    BOOL wddm_foreign;
    BOOL wddm_warp_view;
    LONG wddm_memory_adapter;
    struct dxgi_status_list budget_changed;
    struct dxgi_status_list protection_teardown;
    SRWLOCK wddm_outputs_lock;
    struct dxgi_adapter_output *wddm_outputs;
    unsigned int wddm_output_count;
    HMODULE software_module;
#endif
};

HRESULT dxgi_adapter_create(struct dxgi_factory *factory, UINT ordinal,
        struct dxgi_adapter **adapter);
struct dxgi_adapter *unsafe_impl_from_IDXGIAdapter(IDXGIAdapter *iface);

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
/* IDXGISwapChain */
struct d3d11_swapchain
{
    IDXGISwapChain4 IDXGISwapChain4_iface;
    LONG refcount;
    struct dxgi_private_store private_store;
    struct wined3d_swapchain *wined3d_swapchain;
    struct wined3d_swapchain_state_parent state_parent;
    IWineDXGIDevice *device;
    IWineDXGIFactory *factory;

    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_desc;
#ifdef __LIBERNT__
    DXGI_ALPHA_MODE alpha_mode;
    UINT flags;
    DXGI_USAGE usage;
    DXGI_SCALING scaling;
    DXGI_RGBA background;
    BOOL null_driver;
    BOOL composition;
    BOOL composition_bound;
    BOOL presented;
    UINT source_width;
    UINT source_height;
    DXGI_MATRIX_3X2_F transform;
#endif
    IDXGIOutput *target;
    LONG present_count;
    LONG in_set_fullscreen_state;
};

HRESULT d3d11_swapchain_init(struct d3d11_swapchain *swapchain, struct dxgi_device *device,
        struct wined3d_swapchain_desc *desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen_desc);
#endif

HRESULT d3d12_swapchain_create(IWineDXGIFactory *factory, ID3D12CommandQueue *queue, HWND window,
        const DXGI_SWAP_CHAIN_DESC1 *swapchain_desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen_desc,
        IDXGISwapChain1 **swapchain);

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
HRESULT dxgi_get_wddm_adapter_desc(LUID luid, DXGI_ADAPTER_DESC3 *desc);
BOOL dxgi_wddm_adapters_mix_fences(void);
LONG dxgi_open_wddm_adapter(LUID luid);
void dxgi_close_wddm_adapter(LONG kmt_adapter);
HRESULT dxgi_set_wddm_video_memory_reservation(LONG kmt_adapter, UINT node_index,
        DXGI_MEMORY_SEGMENT_GROUP segment_group, UINT64 reservation);
HRESULT dxgi_get_shared_resource_luid(HANDLE resource, LUID *luid);
HRESULT dxgi_query_wddm_video_memory_info(LONG kmt_adapter, UINT node_index, DXGI_MEMORY_SEGMENT_GROUP segment_group,
        DXGI_QUERY_VIDEO_MEMORY_INFO *info);
BOOL dxgi_wddm_adapter_is_render_only_software(LUID luid);
BOOL dxgi_wddm_adapter_is_software_render(LUID luid);
BOOL dxgi_wddm_adapter_has_d3d11_umd(LUID luid);
HRESULT dxgi_get_wddm_umd_version(LUID luid, LARGE_INTEGER *version);
BOOL dxgi_wddm_adapters_have_d3d11_umd(void);
BOOL dxgi_wddm_adapter_supports_mpo(LUID luid);
HRESULT dxgi_get_wddm_adapter(struct dxgi_factory *factory, UINT wddm_adapter_idx, DXGI_GPU_PREFERENCE preference,
        UINT *wined3d_adapter_idx, LUID *luid, BOOL *foreign);
DXGI_GPU_PREFERENCE dxgi_get_user_gpu_preference(void);
HRESULT dxgi_get_wddm_output_device_name(struct dxgi_factory *factory, const LUID *luid,
        UINT output_idx, WCHAR device_name[CCHDEVICENAME]);
BOOL dxgi_wddm_display_is_detached(const WCHAR *device_name);
BOOL dxgi_wddm_display_is_primary(const WCHAR *device_name);
HRESULT dxgi_wait_wddm_vblank(const WCHAR *device_name);
BOOL dxgi_wddm_gamma_supported(const WCHAR *device_name);
HRESULT dxgi_set_wddm_gamma(const WCHAR *device_name, struct dxgi_output_gamma *gamma);
void dxgi_reset_wddm_gamma(struct dxgi_output_gamma *gamma);
void dxgi_get_wddm_output_color(const WCHAR *device_name, DXGI_OUTPUT_DESC1 *desc);
#endif

BOOL dxgi_validate_swapchain_desc(const DXGI_SWAP_CHAIN_DESC1 *desc);
BOOL dxgi_validate_swapchain_fullscreen_desc(const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *desc);

#if !defined(__LIBERNT__) || !defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)
/* IDXGISurface/IDXGIResource */
struct dxgi_resource
{
    IDXGISurface2 IDXGISurface2_iface;
    IDXGIResource1 IDXGIResource1_iface;
    IUnknown IUnknown_iface;
    IUnknown *outer_unknown;
    LONG refcount;
    struct dxgi_private_store private_store;
    IDXGIDevice *device;
    IDXGIResource1 *parent_resource;
    struct wined3d_resource *wined3d_resource;
    unsigned int subresource_idx;
    HDC dc;
};

HRESULT dxgi_resource_init(struct dxgi_resource *resource, IDXGIDevice *device,
        IUnknown *outer, BOOL needs_surface, struct wined3d_resource *wined3d_resource,
        IDXGIResource1 *parent_resource, unsigned int subresource_index);
#endif

#endif /* __WINE_DXGI_PRIVATE_H */
