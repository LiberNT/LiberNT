/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive optimization backend over the LiberNT NTFS library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include "sdk/lib/defrag/defrag.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VOLUME_COMPRESSED 0x1
#define VOLUME_SPARSE 0x2

BOOL VolumeReserve(const char *Image, ULONGLONG Sectors);
BOOL VolumeFormat(const char *Image, ULONGLONG Sectors, ULONG SectorsPerCluster);
BOOL VolumeOpen(const char *Image, DEFRAG_BACKEND *Backend);
VOID VolumeClose(VOID);
BOOL VolumeCreate(PCWSTR Path, BOOL Directory, ULONG Flags);
BOOL VolumeWrite(PCWSTR Path, ULONGLONG Offset, const UCHAR *Data, ULONG Length);
BOOL VolumeRead(PCWSTR Path, ULONGLONG Offset, UCHAR *Data, ULONG Length);
BOOL VolumeDelete(PCWSTR Path);
ULONGLONG VolumeCheckErrors(VOID);

#ifdef __cplusplus
}
#endif
