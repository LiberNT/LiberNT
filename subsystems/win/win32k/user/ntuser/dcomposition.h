/* SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>
 */
#pragma once

VOID IntDCompositionDisconnectProcess(PEPROCESS Process);
VOID IntDCompositionCleanupProcess(PPROCESSINFO ProcessInfo);
VOID IntDCompositionOnWindowDestroy(_In_ PWND Wnd);
ULONG IntDCompositionQueryWindowTargets(_In_ PWND Wnd);
PWND IntDCompositionNextTargetWindow(_In_ PWND TopWnd, _Inout_ PUINT BindingId);
BOOLEAN IntDCompositionHasPending(VOID);
NTSTATUS IntDCompositionCall(_In_ PVOID pUser);
BOOLEAN IntDCompositionHasInputRegions(VOID);
BOOLEAN IntDCompositionInputFromPoint(_In_ HWND Window, _In_ BOOLEAN Topmost, _In_ LONG X, _In_ LONG Y,
                                      _Out_ HWND *SinkWindow, _Out_writes_(16) FLOATL *Transform);
