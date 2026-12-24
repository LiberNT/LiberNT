/*
 * PROJECT:     LiberNT CTF
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     The table of cookies that all threads of a process share
 * COPYRIGHT:   Copyright 2008 Aric Stewart, CodeWeavers
 *              Copyright 2026 LiberNT
 */

#pragma once

typedef struct
{
    DWORD id;
    DWORD magic;
    LPVOID data;
} CookieInternal;

typedef struct
{
    SRWLOCK lock;
    CookieInternal *cookies;
    UINT id_last;
    UINT array_size;
} COOKIE_TABLE;

static inline DWORD CookieTable_AddLocked(COOKIE_TABLE *table, DWORD magic, LPVOID data)
{
    UINT i;

    for (i = 0; i < table->id_last; i++)
        if (table->cookies[i].id == 0) break;

    if (i == table->array_size)
    {
        UINT size = table->array_size ? table->array_size * 2 : 10;
        CookieInternal *cookies = (CookieInternal *)(table->cookies ?
            cicMemReCalloc(table->cookies, size, sizeof(CookieInternal)) :
            cicMemAllocClear(size * sizeof(CookieInternal)));
        if (!cookies)
            return 0;
        table->cookies = cookies;
        table->array_size = size;
    }

    table->cookies[i].id = i + 1;
    table->cookies[i].magic = magic;
    table->cookies[i].data = data;

    if (i == table->id_last)
        table->id_last++;

    return i + 1;
}

static inline CookieInternal *CookieTable_FindLocked(COOKIE_TABLE *table, DWORD id)
{
    UINT index = id - 1;

    if (index >= table->id_last || table->cookies[index].id == 0)
        return NULL;
    return &table->cookies[index];
}

static inline DWORD CookieTable_Add(COOKIE_TABLE *table, DWORD magic, LPVOID data)
{
    AcquireSRWLockExclusive(&table->lock);
    DWORD id = CookieTable_AddLocked(table, magic, data);
    ReleaseSRWLockExclusive(&table->lock);
    return id;
}

static inline DWORD CookieTable_GetMagic(COOKIE_TABLE *table, DWORD id)
{
    AcquireSRWLockShared(&table->lock);
    CookieInternal *cookie = CookieTable_FindLocked(table, id);
    DWORD magic = cookie ? cookie->magic : 0;
    ReleaseSRWLockShared(&table->lock);
    return magic;
}

static inline LPVOID CookieTable_GetData(COOKIE_TABLE *table, DWORD id)
{
    AcquireSRWLockShared(&table->lock);
    CookieInternal *cookie = CookieTable_FindLocked(table, id);
    LPVOID data = cookie ? cookie->data : NULL;
    ReleaseSRWLockShared(&table->lock);
    return data;
}

static inline LPVOID CookieTable_Remove(COOKIE_TABLE *table, DWORD id)
{
    LPVOID data = NULL;

    AcquireSRWLockExclusive(&table->lock);
    CookieInternal *cookie = CookieTable_FindLocked(table, id);
    if (cookie)
    {
        data = cookie->data;
        cookie->id = 0;
    }
    ReleaseSRWLockExclusive(&table->lock);
    return data;
}

static inline HRESULT CookieTable_AddGuid(COOKIE_TABLE *table, DWORD magic, REFGUID guid, DWORD *id)
{
    HRESULT hr = S_OK;

    *id = 0;
    AcquireSRWLockExclusive(&table->lock);
    for (UINT i = 0; i < table->id_last && !*id; i++)
    {
        const CookieInternal *cookie = &table->cookies[i];
        if (cookie->id != 0 && cookie->magic == magic && *(const GUID *)cookie->data == guid)
            *id = cookie->id;
    }
    if (!*id)
    {
        GUID *copy = (GUID *)cicMemAlloc(sizeof(GUID));
        if (copy)
        {
            *copy = guid;
            *id = CookieTable_AddLocked(table, magic, copy);
        }
        if (!*id)
        {
            cicMemFree(copy);
            hr = E_OUTOFMEMORY;
        }
    }
    ReleaseSRWLockExclusive(&table->lock);
    return hr;
}
