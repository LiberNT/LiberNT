/* SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>
 */
#pragma once

VOID IntDCompositionDisconnectProcess(PEPROCESS Process);
VOID IntDCompositionCleanupProcess(PPROCESSINFO ProcessInfo);
VOID IntDCompositionOnWindowDestroy(_In_ PWND Wnd);
ULONG IntDCompositionQueryWindowTargets(_In_ PWND Wnd);
BOOLEAN IntDCompositionHasPending(VOID);
NTSTATUS IntDCompositionCall(_In_ PVOID pUser);
