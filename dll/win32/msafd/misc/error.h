/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winsock status translation and shutdown completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

INT
MsafdCompletionError(_In_ NTSTATUS Status);

INT
MsafdRoutineError(_In_ NTSTATUS Status);

ULONG
MsafdDisconnectType(_In_ INT How);

VOID
MsafdRecordShutdown(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Type,
    _In_ NTSTATUS Status);
