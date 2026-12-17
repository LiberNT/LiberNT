/*
 * Copyright 2016 Józef Kucia for CodeWeavers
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

#include "vkd3d_private.h"

/* ID3D12ShaderCacheSession */
#define D3D12_CACHE_BUCKET_COUNT 256
#define D3D12_CACHE_FILE_MAGIC 0x3143534cu
#define D3D12_CACHE_FILE_FORMAT 1

struct d3d12_cache_record
{
    struct d3d12_cache_record *bucket_next;
    struct d3d12_cache_record *older, *newer;
    uint32_t hash;
    unsigned int key_size, value_size;
    uint64_t value_offset;
    uint8_t *value;
    uint8_t key[];
};

struct d3d12_cache_file_header
{
    uint32_t magic;
    uint32_t format;
    uint64_t version;
};

struct d3d12_cache_file_record
{
    uint32_t key_size;
    uint32_t value_size;
};

struct d3d12_shader_cache
{
    struct list entry;
    D3D12_SHADER_CACHE_SESSION_DESC desc;
    unsigned int session_count;
    bool delete_on_destroy;
    struct vkd3d_mutex mutex;
    struct d3d12_cache_record *buckets[D3D12_CACHE_BUCKET_COUNT];
    struct d3d12_cache_record *newest, *oldest;
    unsigned int resident_count;
    uint64_t resident_size;
    HANDLE file;
    WCHAR path[MAX_PATH];
};

struct d3d12_cache_session
{
    ID3D12ShaderCacheSession ID3D12ShaderCacheSession_iface;
    IUnknown IUnknown_iface;
    unsigned int refcount;

    ID3D12Device *device;
    struct vkd3d_private_store private_store;
    struct d3d12_shader_cache *cache;
};

static struct vkd3d_mutex cache_list_mutex = VKD3D_MUTEX_INITIALIZER;
static struct list cache_list = LIST_INIT(cache_list);
static bool cache_list_disabled;

static uint32_t d3d12_cache_hash(const void *key, unsigned int size)
{
    const uint8_t *bytes = key;
    uint32_t hash = 2166136261u;
    unsigned int i;

    for (i = 0; i < size; ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static struct d3d12_cache_record *d3d12_cache_lookup(struct d3d12_shader_cache *cache,
        const void *key, unsigned int size, uint32_t hash)
{
    struct d3d12_cache_record *record;

    for (record = cache->buckets[hash % D3D12_CACHE_BUCKET_COUNT]; record; record = record->bucket_next)
    {
        if (record->hash == hash && record->key_size == size && !memcmp(record->key, key, size))
            return record;
    }
    return NULL;
}

static void d3d12_cache_unlink(struct d3d12_shader_cache *cache, struct d3d12_cache_record *record)
{
    if (record->older)
        record->older->newer = record->newer;
    else
        cache->oldest = record->newer;
    if (record->newer)
        record->newer->older = record->older;
    else
        cache->newest = record->older;
    record->older = record->newer = NULL;
}

static void d3d12_cache_link_newest(struct d3d12_shader_cache *cache, struct d3d12_cache_record *record)
{
    record->older = cache->newest;
    record->newer = NULL;
    if (cache->newest)
        cache->newest->newer = record;
    else
        cache->oldest = record;
    cache->newest = record;
}

static void d3d12_cache_drop_value(struct d3d12_shader_cache *cache, struct d3d12_cache_record *record)
{
    d3d12_cache_unlink(cache, record);
    --cache->resident_count;
    cache->resident_size -= record->key_size + record->value_size;
    vkd3d_free(record->value);
    record->value = NULL;
}

static void d3d12_cache_remove(struct d3d12_shader_cache *cache, struct d3d12_cache_record *record)
{
    struct d3d12_cache_record **link = &cache->buckets[record->hash % D3D12_CACHE_BUCKET_COUNT];

    while (*link != record)
        link = &(*link)->bucket_next;
    *link = record->bucket_next;
    if (record->value)
        d3d12_cache_drop_value(cache, record);
    vkd3d_free(record);
}

static void d3d12_cache_make_room(struct d3d12_shader_cache *cache, uint64_t size)
{
    while (cache->oldest && (cache->resident_count >= cache->desc.MaximumInMemoryCacheEntries
            || cache->resident_size + size > cache->desc.MaximumInMemoryCacheSizeBytes))
    {
        if (cache->desc.Mode == D3D12_SHADER_CACHE_MODE_MEMORY)
            d3d12_cache_remove(cache, cache->oldest);
        else
            d3d12_cache_drop_value(cache, cache->oldest);
    }
}

static void d3d12_cache_set_offset(OVERLAPPED *overlapped, uint64_t offset)
{
    memset(overlapped, 0, sizeof(*overlapped));
    overlapped->u.s.Offset = (DWORD)offset;
    overlapped->u.s.OffsetHigh = (DWORD)(offset >> 32);
}

static bool d3d12_cache_make_resident(struct d3d12_shader_cache *cache, struct d3d12_cache_record *record,
        const void *value)
{
    OVERLAPPED overlapped;
    uint8_t *copy;
    DWORD read;

    if (!(copy = vkd3d_malloc(record->value_size)))
        return false;
    if (value)
    {
        memcpy(copy, value, record->value_size);
    }
    else
    {
        d3d12_cache_set_offset(&overlapped, record->value_offset);
        if (!ReadFile(cache->file, copy, record->value_size, &read, &overlapped) || read != record->value_size)
        {
            WARN("Failed to read %u bytes at %#"PRIx64" from %s.\n", record->value_size,
                    record->value_offset, debugstr_w(cache->path, sizeof(WCHAR)));
            vkd3d_free(copy);
            return false;
        }
    }
    d3d12_cache_make_room(cache, record->key_size + record->value_size);
    record->value = copy;
    ++cache->resident_count;
    cache->resident_size += record->key_size + record->value_size;
    d3d12_cache_link_newest(cache, record);
    return true;
}

static struct d3d12_cache_record *d3d12_cache_add(struct d3d12_shader_cache *cache, const void *key,
        unsigned int key_size, uint32_t hash, unsigned int value_size, uint64_t value_offset)
{
    struct d3d12_cache_record *record;

    if (!(record = vkd3d_calloc(1, offsetof(struct d3d12_cache_record, key) + key_size)))
        return NULL;
    record->hash = hash;
    record->key_size = key_size;
    record->value_size = value_size;
    record->value_offset = value_offset;
    memcpy(record->key, key, key_size);
    record->bucket_next = cache->buckets[hash % D3D12_CACHE_BUCKET_COUNT];
    cache->buckets[hash % D3D12_CACHE_BUCKET_COUNT] = record;
    return record;
}

static HRESULT d3d12_cache_reset_file(struct d3d12_shader_cache *cache)
{
    struct d3d12_cache_file_header header = {D3D12_CACHE_FILE_MAGIC, D3D12_CACHE_FILE_FORMAT, cache->desc.Version};
    LARGE_INTEGER zero = {{0}};
    DWORD written;

    if (!SetFilePointerEx(cache->file, zero, NULL, FILE_BEGIN) || !SetEndOfFile(cache->file)
            || !WriteFile(cache->file, &header, sizeof(header), &written, NULL) || written != sizeof(header))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

static HRESULT d3d12_cache_load_file(struct d3d12_shader_cache *cache)
{
    const struct d3d12_cache_file_header *header;
    const struct d3d12_cache_file_record *record;
    uint64_t offset, next, end;
    LARGE_INTEGER size;
    const uint8_t *view;
    HANDLE mapping;
    uint32_t hash;
    bool valid;

    if (!GetFileSizeEx(cache->file, &size))
        return HRESULT_FROM_WIN32(GetLastError());
    if (size.QuadPart < (LONGLONG)sizeof(*header))
        return d3d12_cache_reset_file(cache);

    if (!(mapping = CreateFileMappingW(cache->file, NULL, PAGE_READONLY, 0, 0, NULL)))
        return HRESULT_FROM_WIN32(GetLastError());
    view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    if (!view)
        return HRESULT_FROM_WIN32(GetLastError());

    header = (const struct d3d12_cache_file_header *)view;
    valid = header->magic == D3D12_CACHE_FILE_MAGIC && header->format == D3D12_CACHE_FILE_FORMAT
            && header->version == cache->desc.Version;
    offset = sizeof(*header);
    end = size.QuadPart;
    while (valid && end - offset >= sizeof(*record))
    {
        record = (const struct d3d12_cache_file_record *)(view + offset);
        next = offset + sizeof(*record) + record->key_size + record->value_size;
        if (!record->key_size || !record->value_size || next > end)
            break;
        hash = d3d12_cache_hash(record + 1, record->key_size);
        if (!d3d12_cache_lookup(cache, record + 1, record->key_size, hash)
                && !d3d12_cache_add(cache, record + 1, record->key_size, hash, record->value_size,
                offset + sizeof(*record) + record->key_size))
        {
            offset = end;
            break;
        }
        offset = next;
    }
    UnmapViewOfFile(view);

    if (!valid)
        return d3d12_cache_reset_file(cache);
    if (offset != end)
    {
        size.QuadPart = offset;
        if (!SetFilePointerEx(cache->file, size, NULL, FILE_BEGIN) || !SetEndOfFile(cache->file))
            return HRESULT_FROM_WIN32(GetLastError());
    }
    return S_OK;
}

static HRESULT d3d12_cache_open_file(struct d3d12_shader_cache *cache)
{
    const GUID *id = &cache->desc.Identifier;
    WCHAR directory[MAX_PATH];
    DWORD length;

    if (cache->desc.Flags & D3D12_SHADER_CACHE_FLAG_USE_WORKING_DIR)
    {
        length = GetCurrentDirectoryW(ARRAY_SIZE(directory), directory);
    }
    else if ((length = GetTempPathW(ARRAY_SIZE(directory), directory)) && length < ARRAY_SIZE(directory) - 10)
    {
        wcscat(directory, L"D3DSCache");
        CreateDirectoryW(directory, NULL);
        length += 9;
    }
    if (!length || length >= ARRAY_SIZE(directory) - 48)
        return E_FAIL;
    _snwprintf(cache->path, ARRAY_SIZE(cache->path), L"%s%s%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X.val",
            directory, directory[length - 1] == '\\' ? L"" : L"\\", id->Data1, id->Data2, id->Data3,
            id->Data4[0], id->Data4[1], id->Data4[2], id->Data4[3], id->Data4[4], id->Data4[5], id->Data4[6],
            id->Data4[7]);
    cache->file = CreateFileW(cache->path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE, NULL, OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, NULL);
    if (cache->file == INVALID_HANDLE_VALUE)
    {
        cache->file = NULL;
        if (GetLastError() == ERROR_SHARING_VIOLATION)
            return E_INVALIDARG;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    return d3d12_cache_load_file(cache);
}

static HRESULT d3d12_cache_append(struct d3d12_shader_cache *cache, const void *key, unsigned int key_size,
        const void *value, unsigned int value_size, uint64_t *value_offset)
{
    struct d3d12_cache_file_record header = {key_size, value_size};
    size_t size = sizeof(header) + key_size + (size_t)value_size;
    OVERLAPPED overlapped;
    LARGE_INTEGER end;
    HRESULT hr = S_OK;
    uint8_t *buffer;
    DWORD written;

    if (!(buffer = vkd3d_malloc(size)))
        return E_OUTOFMEMORY;
    memcpy(buffer, &header, sizeof(header));
    memcpy(buffer + sizeof(header), key, key_size);
    memcpy(buffer + sizeof(header) + key_size, value, value_size);

    if (!GetFileSizeEx(cache->file, &end))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    else if ((uint64_t)end.QuadPart + size > cache->desc.MaximumValueFileSizeBytes)
    {
        hr = DXGI_ERROR_CACHE_FULL;
    }
    else
    {
        d3d12_cache_set_offset(&overlapped, end.QuadPart);
        if (!WriteFile(cache->file, buffer, size, &written, &overlapped) || written != size)
            hr = HRESULT_FROM_WIN32(GetLastError());
        else
            *value_offset = end.QuadPart + sizeof(header) + key_size;
    }
    vkd3d_free(buffer);
    return hr;
}

static void d3d12_shader_cache_destroy(struct d3d12_shader_cache *cache)
{
    unsigned int i;

    for (i = 0; i < D3D12_CACHE_BUCKET_COUNT; ++i)
    {
        while (cache->buckets[i])
            d3d12_cache_remove(cache, cache->buckets[i]);
    }
    if (cache->file)
    {
        CloseHandle(cache->file);
        if (cache->delete_on_destroy)
            DeleteFileW(cache->path);
    }
    vkd3d_mutex_destroy(&cache->mutex);
    vkd3d_free(cache);
}

static HRESULT d3d12_shader_cache_acquire(const D3D12_SHADER_CACHE_SESSION_DESC *desc,
        struct d3d12_shader_cache **out)
{
    struct d3d12_shader_cache *cache;
    HRESULT hr = S_OK;

    vkd3d_mutex_lock(&cache_list_mutex);
    LIST_FOR_EACH_ENTRY(cache, &cache_list, struct d3d12_shader_cache, entry)
    {
        if (!memcmp(&cache->desc.Identifier, &desc->Identifier, sizeof(desc->Identifier)))
        {
            if (cache->desc.Version != desc->Version)
            {
                WARN("Version mismatch: existing %"PRIu64", new %"PRIu64".\n", cache->desc.Version, desc->Version);
                hr = DXGI_ERROR_ALREADY_EXISTS;
            }
            else
            {
                ++cache->session_count;
                *out = cache;
            }
            vkd3d_mutex_unlock(&cache_list_mutex);
            return hr;
        }
    }

    if (!(cache = vkd3d_calloc(1, sizeof(*cache))))
    {
        vkd3d_mutex_unlock(&cache_list_mutex);
        return E_OUTOFMEMORY;
    }
    cache->desc = *desc;
    cache->session_count = 1;
    vkd3d_mutex_init(&cache->mutex);
    if (desc->Mode == D3D12_SHADER_CACHE_MODE_DISK && FAILED(hr = d3d12_cache_open_file(cache)))
    {
        WARN("Failed to open the cache file %s, hr %s.\n", debugstr_w(cache->path, sizeof(WCHAR)),
                debugstr_hresult(hr));
        d3d12_shader_cache_destroy(cache);
        vkd3d_mutex_unlock(&cache_list_mutex);
        return hr;
    }
    list_add_tail(&cache_list, &cache->entry);
    vkd3d_mutex_unlock(&cache_list_mutex);
    *out = cache;
    return S_OK;
}

static void d3d12_shader_cache_release(struct d3d12_shader_cache *cache)
{
    vkd3d_mutex_lock(&cache_list_mutex);
    if (--cache->session_count)
    {
        vkd3d_mutex_unlock(&cache_list_mutex);
        return;
    }
    list_remove(&cache->entry);
    vkd3d_mutex_unlock(&cache_list_mutex);
    d3d12_shader_cache_destroy(cache);
}

static inline struct d3d12_cache_session *impl_from_ID3D12ShaderCacheSession(ID3D12ShaderCacheSession *iface)
{
    return CONTAINING_RECORD(iface, struct d3d12_cache_session, ID3D12ShaderCacheSession_iface);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_QueryInterface(ID3D12ShaderCacheSession *iface,
        REFIID iid, void **object)
{
    TRACE("iface %p, iid %s, object %p.\n", iface, debugstr_guid(iid), object);

    if (!object)
    {
        WARN("Output pointer is NULL, returning E_POINTER.\n");
        return E_POINTER;
    }

    if (IsEqualGUID(iid, &IID_ID3D12ShaderCacheSession)
            || IsEqualGUID(iid, &IID_ID3D12DeviceChild)
            || IsEqualGUID(iid, &IID_ID3D12Object))
    {
        ID3D12ShaderCacheSession_AddRef(iface);
        *object = iface;
        return S_OK;
    }
    if (IsEqualGUID(iid, &IID_IUnknown))
    {
        ID3D12ShaderCacheSession_AddRef(iface);
        *object = &impl_from_ID3D12ShaderCacheSession(iface)->IUnknown_iface;
        return S_OK;
    }

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));

    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d3d12_cache_session_AddRef(ID3D12ShaderCacheSession *iface)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);
    unsigned int refcount = vkd3d_atomic_increment_u32(&session->refcount);

    TRACE("%p increasing refcount to %u.\n", session, refcount);

    return refcount;
}

static void d3d12_cache_session_destroy(struct d3d12_cache_session *session)
{
    ID3D12Device *device = session->device;

    TRACE("Destroying cache session %p.\n", session);

    if (session->cache)
        d3d12_shader_cache_release(session->cache);
    vkd3d_private_store_destroy(&session->private_store);
    vkd3d_free(session);

    ID3D12Device_Release(device);
}

static ULONG STDMETHODCALLTYPE d3d12_cache_session_Release(ID3D12ShaderCacheSession *iface)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);
    unsigned int refcount = vkd3d_atomic_decrement_u32(&session->refcount);

    TRACE("%p decreasing refcount to %u.\n", session, refcount);

    if (!refcount)
        d3d12_cache_session_destroy(session);

    return refcount;
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_GetPrivateData(ID3D12ShaderCacheSession *iface,
        REFGUID guid, UINT *data_size, void *data)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p, guid %s, data_size %p, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return vkd3d_get_private_data(&session->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_SetPrivateData(ID3D12ShaderCacheSession *iface,
        REFGUID guid, UINT data_size, const void *data)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p, guid %s, data_size %u, data %p.\n", iface, debugstr_guid(guid), data_size, data);

    return vkd3d_set_private_data(&session->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_SetPrivateDataInterface(
        ID3D12ShaderCacheSession *iface, REFGUID guid, const IUnknown *data)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p, guid %s, data %p.\n", iface, debugstr_guid(guid), data);

    return vkd3d_set_private_data_interface(&session->private_store, guid, data);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_SetName(ID3D12ShaderCacheSession *iface,
        const WCHAR *name)
{
    TRACE("iface %p, name %s.\n", iface, debugstr_w(name, sizeof(WCHAR)));

    return name ? S_OK : E_INVALIDARG;
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_GetDevice(ID3D12ShaderCacheSession *iface,
        REFIID iid, void **device)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p, iid %s, device %p.\n", iface, debugstr_guid(iid), device);

    return ID3D12Device_QueryInterface(session->device, iid, device);
}

static bool d3d12_shader_caches_disabled(void)
{
    bool disabled;

    vkd3d_mutex_lock(&cache_list_mutex);
    disabled = cache_list_disabled;
    vkd3d_mutex_unlock(&cache_list_mutex);
    return disabled;
}

void vkd3d_shader_cache_control(UINT control)
{
    struct d3d12_shader_cache *cache;
    unsigned int i;

    vkd3d_mutex_lock(&cache_list_mutex);
    if (control & D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE)
        cache_list_disabled = true;
    if (control & D3D12_SHADER_CACHE_CONTROL_FLAG_ENABLE)
        cache_list_disabled = false;
    if (control & D3D12_SHADER_CACHE_CONTROL_FLAG_CLEAR)
    {
        LIST_FOR_EACH_ENTRY(cache, &cache_list, struct d3d12_shader_cache, entry)
        {
            vkd3d_mutex_lock(&cache->mutex);
            for (i = 0; i < D3D12_CACHE_BUCKET_COUNT; ++i)
            {
                while (cache->buckets[i])
                    d3d12_cache_remove(cache, cache->buckets[i]);
            }
            if (cache->file && cache->file != INVALID_HANDLE_VALUE)
                d3d12_cache_reset_file(cache);
            vkd3d_mutex_unlock(&cache->mutex);
        }
    }
    vkd3d_mutex_unlock(&cache_list_mutex);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_FindValue(ID3D12ShaderCacheSession *iface,
        const void *key, UINT key_size, void *value, UINT *value_size)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);
    struct d3d12_shader_cache *cache = session->cache;
    struct d3d12_cache_record *record;
    HRESULT hr = S_OK;
    uint32_t hash;

    TRACE("iface %p, key %p, key_size %#x, value %p, value_size %p.\n",
            iface, key, key_size, value, value_size);

    if (!key || !key_size || !value_size)
    {
        WARN("Invalid parameters, returning E_INVALIDARG.\n");
        return E_INVALIDARG;
    }
    if (d3d12_shader_caches_disabled())
        return DXGI_ERROR_NOT_FOUND;

    hash = d3d12_cache_hash(key, key_size);
    vkd3d_mutex_lock(&cache->mutex);
    if (!(record = d3d12_cache_lookup(cache, key, key_size, hash)))
    {
        hr = DXGI_ERROR_NOT_FOUND;
    }
    else if (!value)
    {
        *value_size = record->value_size;
    }
    else if (*value_size < record->value_size)
    {
        *value_size = record->value_size;
        hr = DXGI_ERROR_MORE_DATA;
    }
    else if (record->value || d3d12_cache_make_resident(cache, record, NULL))
    {
        memcpy(value, record->value, record->value_size);
        *value_size = record->value_size;
    }
    else
    {
        hr = DXGI_ERROR_CACHE_CORRUPT;
    }
    vkd3d_mutex_unlock(&cache->mutex);
    return hr;
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_StoreValue(ID3D12ShaderCacheSession *iface,
        const void *key, UINT key_size, const void *value, UINT value_size)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);
    struct d3d12_shader_cache *cache = session->cache;
    struct d3d12_cache_record *record;
    uint64_t value_offset = 0;
    HRESULT hr = S_OK;
    uint32_t hash;

    TRACE("iface %p, key %p, key_size %#x, value %p, value_size %u.\n",
            iface, key, key_size, value, value_size);

    if (!key || !key_size || !value || !value_size)
    {
        WARN("Invalid input parameters, returning E_INVALIDARG.\n");
        return E_INVALIDARG;
    }
    if (d3d12_shader_caches_disabled())
        return S_OK;

    hash = d3d12_cache_hash(key, key_size);
    vkd3d_mutex_lock(&cache->mutex);
    if (d3d12_cache_lookup(cache, key, key_size, hash))
        hr = DXGI_ERROR_ALREADY_EXISTS;
    else if (cache->file)
        hr = d3d12_cache_append(cache, key, key_size, value, value_size, &value_offset);
    if (SUCCEEDED(hr))
    {
        if (!(record = d3d12_cache_add(cache, key, key_size, hash, value_size, value_offset)))
        {
            hr = E_OUTOFMEMORY;
        }
        else if (!d3d12_cache_make_resident(cache, record, value) && !cache->file)
        {
            d3d12_cache_remove(cache, record);
            hr = E_OUTOFMEMORY;
        }
    }
    vkd3d_mutex_unlock(&cache->mutex);
    return hr;
}

static void STDMETHODCALLTYPE d3d12_cache_session_SetDeleteOnDestroy(ID3D12ShaderCacheSession *iface)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p.\n", iface);

    vkd3d_mutex_lock(&session->cache->mutex);
    session->cache->delete_on_destroy = true;
    vkd3d_mutex_unlock(&session->cache->mutex);
}

static D3D12_SHADER_CACHE_SESSION_DESC * STDMETHODCALLTYPE d3d12_cache_session_GetDesc(
        ID3D12ShaderCacheSession *iface, D3D12_SHADER_CACHE_SESSION_DESC *desc)
{
    struct d3d12_cache_session *session = impl_from_ID3D12ShaderCacheSession(iface);

    TRACE("iface %p.\n", iface);

    *desc = session->cache->desc;
    return desc;
}

static const struct ID3D12ShaderCacheSessionVtbl d3d12_cache_session_vtbl =
{
    /* IUnknown methods */
    d3d12_cache_session_QueryInterface,
    d3d12_cache_session_AddRef,
    d3d12_cache_session_Release,
    /* ID3D12Object methods */
    d3d12_cache_session_GetPrivateData,
    d3d12_cache_session_SetPrivateData,
    d3d12_cache_session_SetPrivateDataInterface,
    d3d12_cache_session_SetName,
    /* ID3D12DeviceChild methods */
    d3d12_cache_session_GetDevice,
    /* ID3D12ShaderCacheSession methods */
    d3d12_cache_session_FindValue,
    d3d12_cache_session_StoreValue,
    d3d12_cache_session_SetDeleteOnDestroy,
    d3d12_cache_session_GetDesc,
};

static inline struct d3d12_cache_session *impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct d3d12_cache_session, IUnknown_iface);
}

static HRESULT STDMETHODCALLTYPE d3d12_cache_session_unknown_QueryInterface(IUnknown *iface, REFIID iid, void **object)
{
    return d3d12_cache_session_QueryInterface(&impl_from_IUnknown(iface)->ID3D12ShaderCacheSession_iface, iid, object);
}

static ULONG STDMETHODCALLTYPE d3d12_cache_session_unknown_AddRef(IUnknown *iface)
{
    return d3d12_cache_session_AddRef(&impl_from_IUnknown(iface)->ID3D12ShaderCacheSession_iface);
}

static ULONG STDMETHODCALLTYPE d3d12_cache_session_unknown_Release(IUnknown *iface)
{
    return d3d12_cache_session_Release(&impl_from_IUnknown(iface)->ID3D12ShaderCacheSession_iface);
}

static const struct IUnknownVtbl d3d12_cache_session_unknown_vtbl =
{
    d3d12_cache_session_unknown_QueryInterface,
    d3d12_cache_session_unknown_AddRef,
    d3d12_cache_session_unknown_Release,
};

HRESULT vkd3d_create_shader_cache_session(ID3D12Device *device, const D3D12_SHADER_CACHE_SESSION_DESC *desc,
        REFIID iid, void **session)
{
    static const UINT valid_flags = D3D12_SHADER_CACHE_FLAG_DRIVER_VERSIONED
            | D3D12_SHADER_CACHE_FLAG_USE_WORKING_DIR;
    D3D12_SHADER_CACHE_SESSION_DESC normalized;
    struct d3d12_cache_session *object;
    static const GUID guid_null = {0};
    HRESULT hr;

    TRACE("device %p, desc %p, iid %s, session %p.\n", device, desc, debugstr_guid(iid), session);

    if (!desc || !memcmp(&desc->Identifier, &guid_null, sizeof(desc->Identifier)))
    {
        WARN("No description or identifier, returning E_INVALIDARG.\n");
        return E_INVALIDARG;
    }
    if (desc->MaximumValueFileSizeBytes > 1024 * 1024 * 1024)
    {
        WARN("Requested size is larger than 1GiB, returning E_INVALIDARG.\n");
        return E_INVALIDARG;
    }
    if (desc->Flags & ~valid_flags)
    {
        WARN("Invalid flags %#x, returning E_INVALIDARG.\n", desc->Flags);
        return E_INVALIDARG;
    }
    if (desc->Mode != D3D12_SHADER_CACHE_MODE_MEMORY && desc->Mode != D3D12_SHADER_CACHE_MODE_DISK)
    {
        WARN("Invalid mode %#x, returning E_INVALIDARG.\n", desc->Mode);
        return E_INVALIDARG;
    }
    if (!session)
    {
        WARN("No output pointer, returning S_FALSE.\n");
        return S_FALSE;
    }
    if (!iid)
    {
        WARN("No interface identifier, returning E_INVALIDARG.\n");
        return E_INVALIDARG;
    }
    *session = NULL;

    normalized = *desc;
    if (!normalized.MaximumValueFileSizeBytes)
        normalized.MaximumValueFileSizeBytes = 128 * 1024 * 1024;
    if (!normalized.MaximumInMemoryCacheSizeBytes)
        normalized.MaximumInMemoryCacheSizeBytes = 1024 * 1024;
    if (!normalized.MaximumInMemoryCacheEntries)
        normalized.MaximumInMemoryCacheEntries = 128;

    if (!(object = vkd3d_calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    object->ID3D12ShaderCacheSession_iface.lpVtbl = &d3d12_cache_session_vtbl;
    object->IUnknown_iface.lpVtbl = &d3d12_cache_session_unknown_vtbl;
    object->refcount = 1;
    if (FAILED(hr = vkd3d_private_store_init(&object->private_store)))
    {
        vkd3d_free(object);
        return hr;
    }
    object->device = device;
    ID3D12Device_AddRef(device);
    if (FAILED(hr = d3d12_shader_cache_acquire(&normalized, &object->cache)))
    {
        d3d12_cache_session_destroy(object);
        return hr;
    }

    hr = ID3D12ShaderCacheSession_QueryInterface(&object->ID3D12ShaderCacheSession_iface, iid, session);
    ID3D12ShaderCacheSession_Release(&object->ID3D12ShaderCacheSession_iface);
    return hr;
}
