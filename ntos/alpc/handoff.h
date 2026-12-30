/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dispatcher handoff to a waiting ALPC receiver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID
FASTCALL
KiSignalAlpcMessage(
    _Inout_ PETHREAD Receiver);

VOID
NTAPI
AlpcpCompleteReplyEx(
    _In_ PKALPC_MESSAGE Message,
    _In_ BOOLEAN Handoff);
