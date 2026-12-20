/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GDI redirection surface in system memory is answered with DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define VOID void
typedef void *PVOID;
typedef char CHAR;
typedef short SHORT;
typedef int LONG;
#define WIN32_LEAN_AND_MEAN
#define _RTLFUNCS_H
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
ULONG NTAPI RtlNtStatusToDosError(LONG Status);
#define MAXULONG 0xffffffff
#include "../../../dll/win32/dwmapi/dxsurface.c"

#include <stdio.h>

#define SHARE 77
#define WINDOW ((HWND)(ULONG_PTR)0x1234)

static BOOL SystemMemory;
static ULONG IssueCalls, CancelCalls, QueryCalls;
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status) { return Status == STATUS_NOT_SUPPORTED ? ERROR_NOT_SUPPORTED : ERROR_GEN_FAILURE; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE InitOnce, PINIT_ONCE_FN InitFn, PVOID Parameter, PVOID *Context) { return InitFn(InitOnce, Parameter, Context); }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION CriticalSection) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION CriticalSection) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION CriticalSection) { }

NTSTATUS APIENTRY D3DKMTOpenAdapterFromLuid(const D3DKMT_OPENADAPTERFROMLUID *Open) { ((D3DKMT_OPENADAPTERFROMLUID *)Open)->hAdapter = 0x10; return STATUS_SUCCESS; }
NTSTATUS APIENTRY D3DKMTCreateDevice(D3DKMT_CREATEDEVICE *Create) { Create->hDevice = 0x20; return STATUS_SUCCESS; }
NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close) { return STATUS_SUCCESS; }

NTSTATUS APIENTRY D3DKMTQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_ADAPTERTYPE *Type = Query->pPrivateDriverData;

    if (Query->Type != KMTQAITYPE_ADAPTERTYPE || Query->PrivateDriverDataSize != sizeof(*Type))
        return STATUS_NOT_SUPPORTED;
    RtlZeroMemory(Type, sizeof(*Type));
    Type->RenderSupported = 1;
    Type->DisplaySupported = 1;
    return STATUS_SUCCESS;
}

static DWM_DX_SHARED_SURFACE_INFO
Info(VOID)
{
    DWM_DX_SHARED_SURFACE_INFO Result;

    RtlZeroMemory(&Result, sizeof(Result));
    Result.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Result.Version = DWM_DX_SURFACE_INFO_VERSION;
    Result.Width = 320;
    Result.Height = 240;
    Result.Pitch = 320 * sizeof(ULONG);
    Result.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    return Result;
}

NTSTATUS APIENTRY D3DKMTQueryResourceInfo(D3DKMT_QUERYRESOURCEINFO *Query)
{
    ++QueryCalls;
    if (Query->hGlobalShare != SHARE || Query->PrivateRuntimeDataSize != sizeof(DWM_DX_SHARED_SURFACE_INFO))
        return STATUS_INVALID_PARAMETER;
    *(DWM_DX_SHARED_SURFACE_INFO *)Query->pPrivateRuntimeData = Info();
    Query->NumAllocations = 1;
    return STATUS_SUCCESS;
}

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    DWM_DX_SURFACE_EXCHANGE *Exchange = (DWM_DX_SURFACE_EXCHANGE *)Param;

    if (Routine != DWM_ROUTINE_DXSURFACE || Exchange->StructSize != sizeof(*Exchange) || Exchange->Window != (ULONG_PTR)WINDOW)
        return (DWORD_PTR)STATUS_INVALID_PARAMETER;
    if (Exchange->Action == DWM_DX_SURFACE_CANCEL_GDI)
    {
        ++CancelCalls;
        return (DWORD_PTR)STATUS_SUCCESS;
    }
    if (Exchange->Action != DWM_DX_SURFACE_ISSUE_GDI)
        return (DWORD_PTR)STATUS_INVALID_PARAMETER;
    ++IssueCalls;
    if (SystemMemory)
    {
        Exchange->Flags = DWM_DX_ISSUE_GDI_SYSTEM_MEMORY;
        Exchange->GlobalShare = 0;
        Exchange->UpdateId = 0;
        return (DWORD_PTR)STATUS_SUCCESS;
    }
    Exchange->Flags = 0;
    Exchange->GlobalShare = SHARE;
    Exchange->UpdateId = 9;
    Exchange->Info = Info();
    return (DWORD_PTR)STATUS_SUCCESS;
}

static HRESULT
Request(HANDLE *Surface, ULONGLONG *UpdateId, UINT *Format)
{
    LUID Luid;

    Luid.LowPart = 0x100;
    Luid.HighPart = 0;
    return DwmpDxGetWindowSharedSurface(WINDOW, Luid, NULL, DWM_DX_REDIRECTION_GDI_SURFACE, Format, Surface, UpdateId);
}

int main(void)
{
    HANDLE Surface;
    ULONGLONG UpdateId;
    UINT Format;
    HRESULT Result;

    SystemMemory = TRUE;
    Result = Request(&Surface, &UpdateId, &Format);
    CHECK(Result == DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI);
    CHECK(Surface == NULL);
    CHECK(UpdateId == 0);
    CHECK(Format == 0);
    CHECK(IssueCalls == 1);
    CHECK(QueryCalls == 0);
    CHECK(CancelCalls == 0);

    SystemMemory = FALSE;
    Result = Request(&Surface, &UpdateId, &Format);
    CHECK(Result == DWM_S_GDI_REDIRECTION_SURFACE);
    CHECK(Surface == (HANDLE)(ULONG_PTR)SHARE);
    CHECK(UpdateId == 9);
    CHECK(Format == D3DDDIFMT_A8R8G8B8);
    CHECK(IssueCalls == 2);
    CHECK(QueryCalls == 1);
    CHECK(CancelCalls == 0);

    printf("%s: %d checks, %d failures\n", __FILE__, Checks, Failures);
    return Failures != 0;
}
