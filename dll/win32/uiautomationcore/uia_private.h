/*
 * Copyright 2022 Connor McAdams for CodeWeavers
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

#define COBJMACROS

#include "uiautomation.h"
#include "uia_classes.h"
#include "wine/list.h"
#include "wine/rbtree.h"
#include "assert.h"

extern HMODULE huia_module;

enum uia_prop_type {
    PROP_TYPE_UNKNOWN,
    PROP_TYPE_ELEM_PROP,
    PROP_TYPE_SPECIAL,
    PROP_TYPE_PATTERN_PROP,
    PROP_TYPE_PATTERN_AVAILABILITY,
};

/*
 * HUIANODEs that have an associated HWND are able to pull data from up to 4
 * different providers:
 *
 * - Override providers are used to override values from all other providers.
 * - Main providers are the base provider for an HUIANODE.
 * - Nonclient providers are used to represent the nonclient area of the HWND.
 * - HWND providers are used to represent data from the HWND as a whole, such
 *   as the bounding box.
 *
 * When a property is requested from the node, each provider is queried in
 * descending order starting with the override provider until either one
 * returns a property or there are no more providers to query.
 */
enum uia_node_prov_type {
#ifdef __LIBERNT__
    PROV_TYPE_ANNOTATION,
#endif
    PROV_TYPE_OVERRIDE,
    PROV_TYPE_MAIN,
    PROV_TYPE_NONCLIENT,
    PROV_TYPE_HWND,
    PROV_TYPE_COUNT,
};

enum uia_node_flags {
    NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS = 0x01,
    NODE_FLAG_NO_PREPARE = 0x02,
    NODE_FLAG_IGNORE_COM_THREADING = 0x04,
};

struct uia_node {
    IWineUiaNode IWineUiaNode_iface;
    LONG ref;

    IWineUiaProvider *prov[PROV_TYPE_COUNT];
    DWORD git_cookie[PROV_TYPE_COUNT];
    int prov_count;
    int parent_link_idx;
    int creator_prov_idx;

    HWND hwnd;
    BOOL no_prepare;
    BOOL nested_node;
    BOOL disconnected;
    int creator_prov_type;
    BOOL ignore_com_threading;
    BOOL ignore_clientside_hwnd_provs;
#ifdef __LIBERNT__
    BOOL no_parent;
#endif

    struct list prov_thread_list_entry;
    struct list node_map_list_entry;
    struct uia_provider_thread_map_entry *map;
};

static inline struct uia_node *impl_from_IWineUiaNode(IWineUiaNode *iface)
{
    return CONTAINING_RECORD(iface, struct uia_node, IWineUiaNode_iface);
}

struct uia_provider {
    IWineUiaProvider IWineUiaProvider_iface;
    LONG ref;

    IRawElementProviderSimple *elprov;
    BOOL refuse_hwnd_node_providers;
    BOOL return_nested_node;
    BOOL parent_check_ran;
    BOOL has_parent;
    HWND hwnd;
};

static inline struct uia_provider *impl_from_IWineUiaProvider(IWineUiaProvider *iface)
{
    return CONTAINING_RECORD(iface, struct uia_provider, IWineUiaProvider_iface);
}

struct uia_event_args
{
    union
    {
        struct UiaEventArgs simple_args;
        struct UiaTextEditTextChangedEventArgs text_edit_args;
    };
    LONG ref;
};

enum uia_event_type {
    EVENT_TYPE_CLIENTSIDE,
    EVENT_TYPE_SERVERSIDE,
};

struct uia_event
{
    IWineUiaEvent IWineUiaEvent_iface;
    LONG ref;

    BOOL desktop_subtree_event;
    SAFEARRAY *runtime_id;
    int event_id;
    int scope;

    IWineUiaEventAdviser **event_advisers;
    int event_advisers_count;
    SIZE_T event_advisers_arr_size;

    struct list event_list_entry;
    struct uia_event_map_entry *event_map_entry;
    LONG event_defunct;

    LONG event_cookie;
    int event_type;
    union
    {
        struct {
            struct UiaCacheRequest cache_req;
            HRESULT (*event_callback)(struct uia_event *, struct uia_event_args *, SAFEARRAY *, BSTR);
            void *callback_data;
            void (*callback_data_release)(void *);

            struct rb_tree win_event_hwnd_map;
            BOOL event_thread_started;
            DWORD git_cookie;
        } clientside;
        struct {
            IWineUiaEvent *event_iface;

            struct rb_entry serverside_event_entry;
            LONG proc_id;
        } serverside;
     } u;
};

typedef HRESULT UiaWineEventCallback(struct uia_event *, struct uia_event_args *, SAFEARRAY *, BSTR);
typedef HRESULT UiaWineEventForEachCallback(struct uia_event *, void *);

static inline void variant_init_bool(VARIANT *v, BOOL val)
{
    V_VT(v) = VT_BOOL;
    V_BOOL(v) = val ? VARIANT_TRUE : VARIANT_FALSE;
}

static inline void variant_init_i4(VARIANT *v, int val)
{
    V_VT(v) = VT_I4;
    V_I4(v) = val;
}

static inline BOOL uia_is_pattern_property_error(HRESULT hr)
{
    return hr == UIA_E_INVALIDOPERATION || hr == UIA_E_ELEMENTNOTAVAILABLE;
}

static inline void get_variant_for_node(HUIANODE node, VARIANT *v)
{
#ifdef _WIN64
    V_VT(v) = VT_I8;
    V_I8(v) = (UINT64)node;
#else
    V_VT(v) = VT_I4;
    V_I4(v) = (UINT32)node;
#endif
}

static inline BOOL uia_array_reserve(void **elements, SIZE_T *capacity, SIZE_T count, SIZE_T size)
{
    SIZE_T max_capacity, new_capacity;
    void *new_elements;

    if (count <= *capacity)
        return TRUE;

    max_capacity = ~(SIZE_T)0 / size;
    if (count > max_capacity)
        return FALSE;

    new_capacity = max(1, *capacity);
    while (new_capacity < count && new_capacity <= max_capacity / 2)
        new_capacity *= 2;
    if (new_capacity < count)
        new_capacity = count;

    new_elements = _recalloc(*elements, new_capacity, size);
    if (!new_elements)
        return FALSE;

    *elements = new_elements;
    *capacity = new_capacity;
    return TRUE;
}

enum provider_method_flags {
    PROV_METHOD_FLAG_RETURN_NODE_LRES = 0x0001,
};

/* uia_client.c */
int get_node_provider_type_at_idx(struct uia_node *node, int idx);
HRESULT get_focus_from_node_provider(IWineUiaNode *node, int idx, LONG flags, VARIANT *ret_val);
HRESULT respond_to_win_event_on_node_provider(IWineUiaNode *node, int idx, DWORD win_event, HWND hwnd, LONG obj_id,
        LONG child_id, IProxyProviderWinEventSink *sink);
HRESULT create_node_from_node_provider(IWineUiaNode *node, int idx, LONG flags, VARIANT *ret_val);
HRESULT attach_event_to_uia_node(HUIANODE node, struct uia_event *event);
HRESULT clone_uia_node(HUIANODE in_node, HUIANODE *out_node);
HRESULT uia_node_register_server_providers(HUIANODE huianode);
HRESULT navigate_uia_node(struct uia_node *node, int nav_dir, HUIANODE *out_node);
HRESULT create_uia_node_from_elprov(IRawElementProviderSimple *elprov, HUIANODE *out_node,
        BOOL get_hwnd_providers, int node_flags);
HRESULT uia_node_from_lresult(LRESULT lr, HUIANODE *huianode, int node_flags);
void uia_node_lresult_release(LRESULT lr);
HRESULT create_uia_node_from_hwnd(HWND hwnd, HUIANODE *out_node, int node_flags);
#ifdef __LIBERNT__
HRESULT uia_node_from_point(POINT pt, HUIANODE *out_node);
HRESULT uia_show_context_menu(IWineUiaNode *node);
HRESULT uia_get_metadata_value(IWineUiaNode *node, int target_id, METADATAID metadata_id, VARIANT *out_val);
#endif
HRESULT uia_condition_check(HUIANODE node, struct UiaCondition *condition);
BOOL uia_condition_matched(HRESULT hr);

/* uia_com_client.c */
HRESULT uia_com_win_event_callback(DWORD event_id, HWND hwnd, LONG obj_id, LONG child_id, DWORD thread_id,
        DWORD event_time);
HRESULT create_uia_iface(IUnknown **iface, BOOL is_cui8);

/* uia_event.c */
HRESULT uia_event_add_win_event_hwnd(struct uia_event *event, HWND hwnd);
HRESULT uia_event_for_each(int event_id, UiaWineEventForEachCallback *callback, void *user_data,
        BOOL clientside_only);
BOOL uia_clientside_event_start_event_thread(struct uia_event *event);
HRESULT create_msaa_provider_from_hwnd(HWND hwnd, int in_child_id, IRawElementProviderSimple **ret_elprov);
HRESULT create_serverside_uia_event(struct uia_event **out_event, LONG process_id, LONG event_cookie);
HRESULT uia_event_add_provider_event_adviser(IRawElementProviderAdviseEvents *advise_events,
        struct uia_event *event);
HRESULT uia_event_add_serverside_event_adviser(IWineUiaEvent *serverside_event, struct uia_event *event);
HRESULT uia_event_advise_node(struct uia_event *event, HUIANODE node);
HRESULT uia_add_clientside_event(HUIANODE huianode, EVENTID event_id, enum TreeScope scope, PROPERTYID *prop_ids,
        int prop_ids_count, struct UiaCacheRequest *cache_req, SAFEARRAY *rt_id, UiaWineEventCallback *cback,
        void *cback_data, void (*release)(void *), HUIAEVENT *huiaevent);
HRESULT uia_event_invoke(HUIANODE node, HUIANODE nav_start_node, struct uia_event_args *args,
        struct uia_event *event);
HRESULT uia_event_check_node_within_event_scope(struct uia_event *event, HUIANODE node, SAFEARRAY *rt_id,
        HUIANODE *clientside_nav_node_out);

/* uia_ids.c */
const struct uia_prop_info *uia_prop_info_from_id(PROPERTYID prop_id);
const struct uia_event_info *uia_event_info_from_id(EVENTID event_id);
const struct uia_pattern_info *uia_pattern_info_from_id(PATTERNID pattern_id);
#ifdef __LIBERNT__
HRESULT uia_get_supported_patterns(IWineUiaNode *node, ULONGLONG *patterns);
HRESULT uia_create_poll_result(ULONGLONG patterns, BOOL properties, SAFEARRAY **ids, SAFEARRAY **names);
const WCHAR *uia_property_programmatic_name(PROPERTYID id);
const WCHAR *uia_pattern_programmatic_name(PATTERNID id);
#endif
const struct uia_control_type_info *uia_control_type_info_from_id(CONTROLTYPEID control_type_id);

HRESULT uia_node_from_focus(struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct);
HRESULT uia_get_updated_cache(HUIANODE node, struct UiaCacheRequest *cache_req, enum NormalizeState normalize_state,
        struct UiaCondition *normalize_cond, SAFEARRAY **out_req, BSTR *tree_struct);
HRESULT uia_navigate(HUIANODE node, enum NavigateDirection dir, struct UiaCondition *nav_condition,
        struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct);
HRESULT uia_cache_export_handles(const struct UiaCacheRequest *request, SAFEARRAY *cache);
IUnknown *uia_query_provider_pattern(IRawElementProviderSimple *provider, PATTERNID id);
IUnknown *uia_pattern_object_provider(HUIAPATTERNOBJECT handle, PATTERNID id);
#ifdef __LIBERNT__
HRESULT uia_export_text_range(HRESULT hr, ITextRangeProvider *provider, HUIATEXTRANGE *out);
HRESULT uia_get_text_range_provider(SAFEARRAY *ranges, LONG index, VARTYPE type, ITextRangeProvider **out);
HRESULT uia_text_pattern_range_from_child(ITextProvider *provider, HUIANODE child, HUIATEXTRANGE *out);
#endif
HRESULT uia_get_window_property(IWindowProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_transform_property(ITransformProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_value_property(IValueProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_range_value_property(IRangeValueProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_scroll_property(IScrollProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_selection_get_bool(ISelectionProvider *provider, PROPERTYID id, BOOL *out);
HRESULT uia_get_selection2_property(ISelectionProvider2 *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out);
HRESULT uia_grid_get_item(IGridProvider *provider, int row, int column, HUIANODE *out);
HRESULT uia_get_grid_item_property(IGridItemProvider *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out);
HRESULT uia_get_spreadsheet_item_property(ISpreadsheetItemProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_styles_property(IStylesProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_annotation_property(IAnnotationProvider *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out);
HRESULT uia_item_container_find_item(IItemContainerProvider *provider, HUIANODE start_after, PROPERTYID id,
        VARIANT value, HUIANODE *out);
HRESULT uia_get_multiple_view_property(IMultipleViewProvider *provider, PROPERTYID id, VARIANT *out);
HRESULT uia_get_table_headers(IUnknown *provider, PROPERTYID id, SAFEARRAY **headers);
static inline HRESULT uia_grid_get_count(IGridProvider *provider, BOOL rows, int *out)
{
    return rows ? IGridProvider_get_RowCount(provider, out) : IGridProvider_get_ColumnCount(provider, out);
}
HRESULT create_hosted_legacy_provider(IRawElementProviderSimple *raw_provider, HWND host, BOOL is_root, IUnknown **out);

/* uia_provider.c */
HRESULT create_base_hwnd_provider(HWND hwnd, IRawElementProviderSimple **elprov);
HRESULT uia_get_hr_for_last_error(void);
#ifdef __LIBERNT__
HRESULT create_nonclient_provider(HWND hwnd, IRawElementProviderSimple **elprov);
#endif
void uia_stop_provider_thread(void);
void uia_provider_thread_remove_node(HUIANODE node);
LRESULT uia_lresult_from_node(HUIANODE huianode);
HRESULT create_default_msaa_provider(HWND hwnd, IRawElementProviderSimple **provider);
#ifdef __LIBERNT__
BOOL is_msaa_provider(IRawElementProviderSimple *provider);
BOOL is_msaa_fragment_root(IRawElementProviderFragmentRoot *root);
#endif
HRESULT create_msaa_provider(IAccessible *acc, LONG child_id, HWND hwnd, BOOL root_acc_known,
        BOOL is_root_acc, IRawElementProviderSimple **elprov);
#ifdef __LIBERNT__
HRESULT uia_get_provider_identity(IRawElementProviderSimple *elprov, BYTE **identity, DWORD *identity_len);
HRESULT create_annotation_provider(BYTE *identity, DWORD identity_len, IRawElementProviderSimple **elprov);
#endif

/* uia_utils.c */
HRESULT register_interface_in_git(IUnknown *iface, REFIID riid, DWORD *ret_cookie);
HRESULT unregister_interface_in_git(DWORD git_cookie);
HRESULT get_interface_in_git(REFIID riid, DWORD git_cookie, IUnknown **ret_iface);
HRESULT write_runtime_id_base(SAFEARRAY *sa, HWND hwnd);
void uia_cache_request_destroy(struct UiaCacheRequest *cache_req);
HRESULT uia_node_from_provider_array_element(SAFEARRAY *selection, LONG index, VARTYPE type, HUIANODE *node);
HRESULT uia_cache_request_clone(struct UiaCacheRequest *dst, struct UiaCacheRequest *src);
HRESULT get_safearray_dim_bounds(SAFEARRAY *sa, UINT dim, LONG *lbound, LONG *elems);
struct uia_search_options {
    HUIANODE boundary;
    enum TreeTraversalOptions order;
};

HRESULT uia_find(HUIANODE node, struct UiaFindParams *params, struct UiaCacheRequest *cache_req,
        const struct uia_search_options *options, SAFEARRAY **result, SAFEARRAY **offsets, SAFEARRAY **tree_structs);

HRESULT get_safearray_bounds(SAFEARRAY *sa, LONG *lbound, LONG *elems);
int uia_compare_safearrays(SAFEARRAY *sa1, SAFEARRAY *sa2, int prop_type);
BOOL uia_hwnd_is_visible(HWND hwnd);
BOOL uia_is_top_level_hwnd(HWND hwnd);
BOOL uia_hwnd_map_check_hwnd(struct rb_tree *hwnd_map, HWND hwnd);
HRESULT uia_hwnd_map_add_hwnd(struct rb_tree *hwnd_map, HWND hwnd);
void uia_hwnd_map_remove_hwnd(struct rb_tree *hwnd_map, HWND hwnd);
void uia_hwnd_map_init(struct rb_tree *hwnd_map);
void uia_hwnd_map_destroy(struct rb_tree *hwnd_map);
