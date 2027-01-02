/*
 * PROJECT:     LiberNT AMD64 emulation host
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The callback table the kernel calls into user mode through
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef NTSTATUS (NTAPI *EMU_USER_CALLBACK)(_In_ PVOID Argument, _In_ ULONG Length);

extern const EMU_USER_CALLBACK EmuCallbackTable[];

NTSTATUS
EmuUserCallback(
    _In_ ULONG Index,
    _In_ PVOID Argument,
    _In_ ULONG Length);
