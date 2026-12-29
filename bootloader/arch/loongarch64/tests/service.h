/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Kernel services for the single-threaded native process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "probe.h"

typedef struct _KI_BOOT_BUFFER
{
    PMI_MDL Mdl;
    PVOID Mapping;
} KI_BOOT_BUFFER;

NTSTATUS KiPinBootBuffer(ULONG64 Address, ULONG Bytes, BOOLEAN Write, KI_BOOT_BUFFER *Buffer);
NTSTATUS KiMapBootBuffer(ULONG64 Address, ULONG Bytes, KI_BOOT_BUFFER *Buffer);
VOID KiReleaseBootBuffer(KI_BOOT_BUFFER *Buffer);

BOOLEAN KiOpenBootHive(PLOADER_PARAMETER_BLOCK Block);
NTSTATUS KiOpenBootKey(KI_BOOT_KEYS *Keys, PCONTEXT Frame);
NTSTATUS KiCloseBootKey(KI_BOOT_KEYS *Keys, ULONG_PTR Handle);
NTSTATUS KiQueryBootValue(KI_BOOT_KEYS *Keys, PCONTEXT Frame, BOOLEAN Enumerate);

NTSTATUS KiCaptureBootInput(ULONG_PTR Address, PVOID Local, ULONG Bytes);
NTSTATUS KiPinBootName(ULONG_PTR Address, PUNICODE_STRING Name, KI_BOOT_BUFFER *Buffer);
NTSTATUS KiOpenBootFile(KI_BOOT_FILES *Files, PCONTEXT Frame);
NTSTATUS KiQueryBootFile(KI_BOOT_FILES *Files, PCONTEXT Frame);
NTSTATUS KiQueryBootAttributes(KI_BOOT_FILES *Files, PCONTEXT Frame);
NTSTATUS KiReadBootHandle(KI_BOOT_FILES *Files, PCONTEXT Frame);
NTSTATUS KiCloseBootFile(KI_BOOT_FILES *Files, ULONG_PTR Handle);
BOOLEAN KiReleaseBootFiles(KI_BOOT_FILES *Files);
