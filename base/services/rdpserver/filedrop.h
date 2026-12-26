/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounded Explorer clipboard snapshots for one authenticated connection
 * COPYRIGHT:   Copyright 2026 phsb <phsb@nsgpremier.com>
 */

#pragma once
#include <windows.h>
#include <shlobj.h>

#define DROP_LIMIT 128
#define DROP_BYTES (8u * 1024 * 1024)
#define DROP_CHUNK 65536u

typedef struct
{
    UINT32 Count, Size, Offset[DROP_LIMIT];
    FILEDESCRIPTORW Files[DROP_LIMIT];
    BYTE *Data;
    WCHAR Folder[MAX_PATH];
    DWORD Created;
} FILE_DROP;

BOOL DropCapture(FILE_DROP *drop, HANDLE token, const BYTE *data, UINT32 length);
BOOL DropPrepare(FILE_DROP *drop, const BYTE *data, UINT32 length);
BOOL DropPublish(FILE_DROP *drop, HANDLE token, BYTE **data, UINT32 *length);
void DropClear(FILE_DROP *drop, HANDLE token);
