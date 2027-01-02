/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * PURPOSE:     USER client procedure table registration
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntdll.h>

static const VOID *RtlpUserPfnClientA;
static const VOID *RtlpUserPfnClientW;
static const VOID *RtlpUserPfnClientWorker;
static ULONG RtlpUserPfnClientWorkerSize;
static LONG RtlpUserPfnInitialized;

/* The tables name the exports below; user32 passes the procedures behind them after its worker table */
#define RTLP_USER_PFN_DEFWINDOWPROC_A 11
#define RTLP_USER_PFN_DEFWINDOWPROC_W 12
#define RTLP_USER_PFN_DIALOGWNDPROC_A 13
#define RTLP_USER_PFN_DIALOGWNDPROC_W 14

NTSTATUS
NTAPI
RtlInitializeNtUserPfn(
    _In_reads_bytes_(ClientASize) const VOID *ClientA,
    _In_ ULONG ClientASize,
    _In_reads_bytes_(ClientWSize) const VOID *ClientW,
    _In_ ULONG ClientWSize,
    _In_reads_bytes_(ClientWorkerSize) const VOID *ClientWorker,
    _In_ ULONG ClientWorkerSize)
{
    if (!ClientA || !ClientW || !ClientWorker ||
        !ClientASize || !ClientWSize || !ClientWorkerSize)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (InterlockedCompareExchange(&RtlpUserPfnInitialized, -1, FALSE) != FALSE)
        return STATUS_INVALID_PARAMETER;

    RtlpUserPfnClientA = ClientA;
    RtlpUserPfnClientW = ClientW;
    RtlpUserPfnClientWorker = ClientWorker;
    RtlpUserPfnClientWorkerSize = ClientWorkerSize;
    InterlockedExchange(&RtlpUserPfnInitialized, TRUE);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlRetrieveNtUserPfn(
    _Out_ const VOID **ClientA,
    _Out_ const VOID **ClientW,
    _Out_ const VOID **ClientWorker)
{
    if (ReadAcquire(&RtlpUserPfnInitialized) != TRUE)
        return STATUS_INVALID_PARAMETER;

    *ClientA = RtlpUserPfnClientA;
    *ClientW = RtlpUserPfnClientW;
    *ClientWorker = RtlpUserPfnClientWorker;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlResetNtUserPfn(VOID)
{
    if (InterlockedCompareExchange(&RtlpUserPfnInitialized, FALSE, TRUE) != TRUE)
        return STATUS_INVALID_PARAMETER;

    return STATUS_SUCCESS;
}

static LRESULT
RtlpCallNtUserPfn(
    _In_ ULONG Index,
    _In_ HWND hWnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    WNDPROC Proc;

    if (ReadAcquire(&RtlpUserPfnInitialized) != TRUE)
        return 0;

    if (RtlpUserPfnClientWorkerSize / sizeof(ULONG64) <= Index)
        return 0;

    Proc = (WNDPROC)(ULONG_PTR)((const ULONG64 *)RtlpUserPfnClientWorker)[Index];
    if (!Proc)
        return 0;

    return Proc(hWnd, Msg, wParam, lParam);
}

LRESULT
WINAPI
NtdllDefWindowProc_A(
    _In_ HWND hWnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return RtlpCallNtUserPfn(RTLP_USER_PFN_DEFWINDOWPROC_A, hWnd, Msg, wParam, lParam);
}

LRESULT
WINAPI
NtdllDefWindowProc_W(
    _In_ HWND hWnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return RtlpCallNtUserPfn(RTLP_USER_PFN_DEFWINDOWPROC_W, hWnd, Msg, wParam, lParam);
}

LRESULT
WINAPI
NtdllDialogWndProc_A(
    _In_ HWND hWnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return RtlpCallNtUserPfn(RTLP_USER_PFN_DIALOGWNDPROC_A, hWnd, Msg, wParam, lParam);
}

LRESULT
WINAPI
NtdllDialogWndProc_W(
    _In_ HWND hWnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return RtlpCallNtUserPfn(RTLP_USER_PFN_DIALOGWNDPROC_W, hWnd, Msg, wParam, lParam);
}
