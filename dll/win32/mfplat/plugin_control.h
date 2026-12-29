/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process-wide Media Foundation plug-in preferences and exclusions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

struct plugin_entry
{
    struct plugin_entry *next;
    CLSID clsid;
    WCHAR *selector;
};

static CRITICAL_SECTION plugin_section = { NULL, -1, 0, 0, 0, 0 };
static struct plugin_entry *preferred_plugins[MF_Plugin_Type_MFT_MatchOutputType + 1];
static struct plugin_entry *disabled_plugins[MF_Plugin_Type_MediaSource + 1];

static struct plugin_entry **plugin_list(DWORD type, BOOL disabled)
{
    if (type >= ARRAY_SIZE(preferred_plugins))
        return NULL;
    if (!disabled)
        return &preferred_plugins[type];
    return &disabled_plugins[type == MF_Plugin_Type_MediaSource ? MF_Plugin_Type_MediaSource : MF_Plugin_Type_MFT];
}

static struct plugin_entry **plugin_find_locked(struct plugin_entry **list, const WCHAR *selector, REFCLSID clsid)
{
    struct plugin_entry *entry;

    assert(plugin_section.OwningThread == ULongToHandle(GetCurrentThreadId()));
    for (; (entry = *list); list = &entry->next)
    {
        if (selector && entry->selector && !wcsicmp(selector, entry->selector))
            break;
        if (clsid && IsEqualCLSID(clsid, &entry->clsid))
            break;
    }
    return list;
}

static void plugin_free_entry(struct plugin_entry *entry)
{
    if (entry)
    {
        free(entry->selector);
        free(entry);
    }
}

static HRESULT plugin_set(DWORD type, BOOL disabled, const WCHAR *selector, REFCLSID clsid, BOOL add)
{
    struct plugin_entry **head = plugin_list(type, disabled), **link, *old, *entry = NULL;

    if (!head || (disabled && !clsid))
        return E_INVALIDARG;
    if (add)
    {
        if (!(entry = calloc(1, sizeof(*entry))))
            return E_OUTOFMEMORY;
        if (selector && !(entry->selector = wcsdup(selector)))
        {
            free(entry);
            return E_OUTOFMEMORY;
        }
        entry->clsid = *clsid;
    }

    EnterCriticalSection(&plugin_section);
    link = plugin_find_locked(head, selector, disabled ? clsid : NULL);
    old = *link;
    if (old)
        *link = old->next;
    if (entry)
    {
        entry->next = *head;
        *head = entry;
    }
    LeaveCriticalSection(&plugin_section);
    plugin_free_entry(old);
    return S_OK;
}

static HRESULT plugin_lookup(DWORD type, const WCHAR *selector, REFCLSID disabled, CLSID *clsid)
{
    struct plugin_entry **head = plugin_list(type, disabled != NULL), *entry;
    HRESULT hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);

    if (!head)
        return E_INVALIDARG;
    EnterCriticalSection(&plugin_section);
    entry = *plugin_find_locked(head, selector, disabled);
    if (entry)
    {
        if (clsid)
            *clsid = entry->clsid;
        hr = S_OK;
    }
    LeaveCriticalSection(&plugin_section);
    return hr;
}

static HRESULT plugin_by_index(DWORD type, BOOL disabled, DWORD index, WCHAR **selector, CLSID *clsid)
{
    struct plugin_entry **head = plugin_list(type, disabled), *entry;
    HRESULT hr = HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);
    WCHAR *copy = NULL, *result;
    SIZE_T size;
    CLSID id;

    if (!head)
        return E_INVALIDARG;

    EnterCriticalSection(&plugin_section);
    for (entry = *head; entry && index; entry = entry->next)
        --index;
    if (entry)
    {
        id = entry->clsid;
        if (!clsid || (!disabled && (!selector || !entry->selector)))
            hr = E_INVALIDARG;
        else if (!disabled && !(copy = wcsdup(entry->selector)))
            hr = E_OUTOFMEMORY;
        else
            hr = S_OK;
    }
    LeaveCriticalSection(&plugin_section);

    if (FAILED(hr))
        return hr;
    if (copy)
    {
        size = (wcslen(copy) + 1) * sizeof(*copy);
        result = CoTaskMemAlloc(size);
        if (result)
            memcpy(result, copy, size);
        free(copy);
        if (!result)
            return E_OUTOFMEMORY;
        *selector = result;
    }
    *clsid = id;
    return S_OK;
}

static HRESULT plugin_create_handler(HKEY key, const WCHAR *selector, REFIID iid, void **handler)
{
    BOOL bytes = IsEqualIID(iid, &IID_IMFByteStreamHandler);
    HRESULT hr = bytes ? MF_E_UNSUPPORTED_BYTESTREAM_TYPE : MF_E_UNSUPPORTED_SCHEME;
    DWORD index = 0, length, type;
    CLSID clsid, preferred;
    BOOL has_preferred;
    WCHAR name[39];
    LONG status;

    has_preferred = plugin_lookup(MF_Plugin_Type_MediaSource, selector, NULL, &preferred) == S_OK;
    if (has_preferred && StringFromGUID2(&preferred, name, ARRAY_SIZE(name)) &&
            !RegQueryValueExW(key, name, NULL, &type, NULL, NULL) && type == REG_SZ &&
            plugin_lookup(MF_Plugin_Type_MediaSource, NULL, &preferred, NULL) != S_OK)
    {
        if (SUCCEEDED(CoCreateInstance(&preferred, NULL, CLSCTX_INPROC_SERVER, iid, handler)))
            return S_OK;
        if (bytes)
            hr = MF_E_INVALIDREQUEST;
    }

    for (;;)
    {
        length = ARRAY_SIZE(name);
        status = RegEnumValueW(key, index++, name, &length, NULL, &type, NULL, NULL);
        if (status == ERROR_MORE_DATA)
            continue;
        if (status)
            break;
        if (type != REG_SZ || FAILED(CLSIDFromString(name, &clsid)))
            continue;
        if (has_preferred && IsEqualCLSID(&preferred, &clsid))
            continue;
        if (plugin_lookup(MF_Plugin_Type_MediaSource, NULL, &clsid, NULL) == S_OK)
            continue;
        if (SUCCEEDED(CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, iid, handler)))
            return S_OK;
        if (bytes)
            hr = MF_E_INVALIDREQUEST;
    }
    return hr;
}

static void plugin_free_list(struct plugin_entry *entry)
{
    while (entry)
    {
        struct plugin_entry *next = entry->next;
        plugin_free_entry(entry);
        entry = next;
    }
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    unsigned int i;

    if (reason == DLL_PROCESS_DETACH && !reserved)
    {
        for (i = 0; i < ARRAY_SIZE(preferred_plugins); ++i)
            plugin_free_list(preferred_plugins[i]);
        for (i = 0; i < ARRAY_SIZE(disabled_plugins); ++i)
            plugin_free_list(disabled_plugins[i]);
        DeleteCriticalSection(&plugin_section);
    }
    return TRUE;
}

static BOOL plugin_matches_local(const struct mft_registration *mft, IClassFactory *factory, REFCLSID clsid)
{
    assert(local_mfts_section.OwningThread == ULongToHandle(GetCurrentThreadId()));
    assert(mft->local);
    if (factory)
        return mft->factory == factory;
    return !mft->factory && clsid && IsEqualCLSID(&mft->clsid, clsid);
}

static void plugin_sort_transforms(struct list *mfts, struct list *sorted, REFGUID category,
        const MFT_REGISTER_TYPE_INFO *input, const MFT_REGISTER_TYPE_INFO *output)
{
    const MFT_REGISTER_TYPE_INFO *format;
    struct mft_registration *mft, *next;
    struct plugin_entry *preferred = NULL;
    struct list discarded;
    WCHAR selector[39];
    DWORD type;

    if (IsEqualGUID(category, &MFT_CATEGORY_AUDIO_DECODER) || IsEqualGUID(category, &MFT_CATEGORY_VIDEO_DECODER)
            || IsEqualGUID(category, &MFT_CATEGORY_DEMULTIPLEXER))
    {
        type = MF_Plugin_Type_MFT;
        format = input;
    }
    else if (IsEqualGUID(category, &MFT_CATEGORY_AUDIO_ENCODER) || IsEqualGUID(category, &MFT_CATEGORY_VIDEO_ENCODER)
            || IsEqualGUID(category, &MFT_CATEGORY_MULTIPLEXER))
    {
        type = MF_Plugin_Type_MFT_MatchOutputType;
        format = output;
    }
    else
        return;

    list_init(&discarded);
    if (format && !StringFromGUID2(&format->guidSubtype, selector, ARRAY_SIZE(selector)))
        format = NULL;

    EnterCriticalSection(&plugin_section);
    if (format)
        preferred = *plugin_find_locked(&preferred_plugins[type], selector, NULL);
    LIST_FOR_EACH_ENTRY_SAFE(mft, next, mfts, struct mft_registration, entry)
    {
        assert(!mft->local);
        assert(!mft->factory);
        if (*plugin_find_locked(&disabled_plugins[MF_Plugin_Type_MFT], NULL, &mft->clsid))
        {
            list_remove(&mft->entry);
            list_add_tail(&discarded, &mft->entry);
        }
        else if (preferred && IsEqualCLSID(&preferred->clsid, &mft->clsid))
        {
            list_remove(&mft->entry);
            list_add_tail(sorted, &mft->entry);
        }
    }
    LeaveCriticalSection(&plugin_section);

    LIST_FOR_EACH_ENTRY_SAFE(mft, next, &discarded, struct mft_registration, entry)
    {
        list_remove(&mft->entry);
        release_mft_registration(mft);
    }
}
