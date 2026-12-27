/*
 * PROJECT:     LiberNT DXGI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-source generation and on-demand exclusive scanout snapshots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct dxgi_scanout_frame
{
    LONG presented;
    LONG version;
    UINT width;
    UINT height;
    LARGE_INTEGER time;
    UINT number;
    BOOL masked;
} DXGI_SCANOUT_FRAME;

static inline LONG64 *dxgi_scanout_generation(LUID adapter, UINT source, HANDLE *control)
{
    WCHAR name[96];
    HANDLE section;
    LONG64 *generation;

    wsprintfW(name, L"Local\\LiberNT.DXGI.%08x%08x.%08x", adapter.HighPart, adapter.LowPart, source);
    section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*generation), name);
    if (!section) return NULL;
    generation = (LONG64 *)MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, sizeof(*generation));
    *control = section;
    return generation;
}

static inline void dxgi_scanout_name(WCHAR *name, LUID adapter, UINT source, LONG64 generation, WCHAR kind)
{
    ULARGE_INTEGER id;
    id.QuadPart = generation;
    wsprintfW(name, L"Local\\LiberNT.DXGI.%08x%08x.%08x.%08x%08x.%c",
            adapter.HighPart, adapter.LowPart, source, id.HighPart, id.LowPart, kind);
}

static inline DWORD dxgi_scanout_size(UINT width, UINT height)
{
    if (!width || !height || width > (MAXDWORD - sizeof(DXGI_SCANOUT_FRAME)) / sizeof(DWORD) / height)
        return 0;
    return (DWORD)sizeof(DXGI_SCANOUT_FRAME) + width * height * sizeof(DWORD);
}
