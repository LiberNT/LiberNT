/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * PURPOSE:     Translate between NVS and NT protection flags
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#define MI_PAGE_GRAPHICS_MASK \
    (PAGE_GRAPHICS_NOACCESS | PAGE_GRAPHICS_READONLY | PAGE_GRAPHICS_READWRITE | PAGE_GRAPHICS_EXECUTE | \
     PAGE_GRAPHICS_EXECUTE_READ | PAGE_GRAPHICS_EXECUTE_READWRITE | PAGE_GRAPHICS_COHERENT | PAGE_GRAPHICS_NOCACHE)

#ifndef PAGE_ENCLAVE_UNVALIDATED
#define PAGE_ENCLAVE_UNVALIDATED 0x20000000
#endif

BOOLEAN MiProtectionFromWin32(_In_ ULONG Win32Protect, _Out_ PULONG Protection);
BOOLEAN MiAllocationProtectionFromWin32(_In_ ULONG Win32Protect, _Out_ PULONG Protection);
NTSTATUS MiProtectChangeFromWin32(_In_ ULONG Win32Protect, _Out_ PULONG Protection);
ULONG MiProtectionToWin32(_In_ ULONG Protection);
