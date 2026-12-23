/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume dismount interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID
NtfsCompleteDismount(_In_ PDEVICE_OBJECT VolumeDeviceObject);
