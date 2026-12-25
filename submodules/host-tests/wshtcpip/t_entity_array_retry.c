/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Entity-array queries retry growth a bounded number of times
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* Keep the host compiler's x86 intrinsic header out of this user-mode Winsock translation unit:
   its mm_malloc helper includes the host C library's sys/types.h, whose socket typedefs conflict
   with the Windows headers being tested. The host runtime supplies the intrinsics this file needs. */
#define __X86INTRIN_H
#define _X86INTRIN_H_INCLUDED
/* The host compiler's byte-swap builtin uses unsigned long on LP64. The NDK declares the
   user-mode byteswap intrinsic through unsigned __int64 (unsigned long long here), which is a
   spurious host-LP64 conflict. iflist.c needs no list/byteswap helpers from that header; provide
   the one RTL conversion prototype it uses and leave the kernel-oriented NDK header out. */
#define _RTLFUNCS_H
#define NT_SUCCESS(Status) ((int)(Status) >= 0)
unsigned int RtlNtStatusToDosError(int Status);
unsigned int DbgPrint(const char *Format, ...);
#include <windef.h>
#include <winioctl.h>
#include "dll/win32/wshtcpip/iflist.c"
#include <stdio.h>

extern ULONG HostChecks, HostCheckFailures;
#define HOST_CHECK(e) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define HOST_CHECK_DONE() (printf("%u checks, %u failures\n", HostChecks, HostCheckFailures), HostCheckFailures ? 1 : 0)

static int DeviceCalls;
static int GrowthFailures;
static int FailDevice;
static int LiveAllocations;
static DWORD LastError;
static ULONG EntityBytesResult;
static union
{
    void *PointerAlign;
    unsigned long long IntegerAlign;
    unsigned char Bytes[1024 * 1024];
} HeapStorage;
static SIZE_T HeapOffset;

LPVOID WINAPI
HeapAlloc(
    HANDLE hHeap,
    DWORD dwFlags,
    SIZE_T dwBytes)
{
    SIZE_T Size = (dwBytes + 15) & ~(SIZE_T)15;
    LPVOID Allocation;

    if (Size == 0)
        Size = 16;
    if (HeapOffset + Size > sizeof(HeapStorage.Bytes))
        return NULL;

    Allocation = HeapStorage.Bytes + HeapOffset;
    HeapOffset += Size;
    LiveAllocations++;
    return Allocation;
}

BOOL WINAPI
HeapFree(
    HANDLE hHeap,
    DWORD dwFlags,
    LPVOID lpMem)
{
    if (lpMem != NULL)
    {
        LiveAllocations--;
        if (LiveAllocations == 0)
            HeapOffset = 0;
    }
    return TRUE;
}

DWORD WINAPI
GetLastError(VOID)
{
    return LastError;
}

BOOL WINAPI
DeviceIoControl(
    HANDLE hDevice,
    DWORD dwIoControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned,
    LPOVERLAPPED lpOverlapped)
{
    ULONG Required;

    DeviceCalls++;
    if (FailDevice)
    {
        LastError = ERROR_GEN_FAILURE;
        return FALSE;
    }

    if (DeviceCalls <= GrowthFailures)
        Required = nOutBufferSize + sizeof(TDIEntityID);
    else
        Required = EntityBytesResult;

    if (Required <= nOutBufferSize)
        RtlZeroMemory(lpOutBuffer, Required);
    *lpBytesReturned = Required;
    LastError = NO_ERROR;
    return TRUE;
}

static VOID
ResetScenario(
    int GrowthFailureCount,
    int Fail,
    ULONG ResultBytes)
{
    DeviceCalls = 0;
    GrowthFailures = GrowthFailureCount;
    FailDevice = Fail;
    EntityBytesResult = ResultBytes;
    LastError = NO_ERROR;
}

static VOID
RunQuery(
    BOOL *Result,
    TDIEntityID **Entities,
    DWORD *Count)
{
    *Entities = NULL;
    *Count = 0xccddeeff;
    *Result = AllocAndGetEntityArray((HANDLE)1, (HANDLE)2, Entities, Count);
}

static VOID
ReleaseResult(
    BOOL Result,
    TDIEntityID *Entities)
{
    if (Result && Entities != NULL)
        HeapFree((HANDLE)2, 0, Entities);
}

int main(void)
{
    BOOL Result;
    TDIEntityID *Entities;
    DWORD Count;

    ResetScenario(0, 0, sizeof(TDIEntityID));
    RunQuery(&Result, &Entities, &Count);
    HOST_CHECK(Result == TRUE);
    HOST_CHECK(DeviceCalls == 1);
    HOST_CHECK(Count == 1);
    HOST_CHECK(Entities != NULL);
    HOST_CHECK(LiveAllocations == 1);
    ReleaseResult(Result, Entities);
    HOST_CHECK(LiveAllocations == 0);

    ResetScenario(1, 0, sizeof(TDIEntityID) * 2);
    RunQuery(&Result, &Entities, &Count);
    HOST_CHECK(Result == TRUE);
    HOST_CHECK(DeviceCalls == 2);
    HOST_CHECK(Count == 2);
    HOST_CHECK(Entities != NULL);
    ReleaseResult(Result, Entities);
    HOST_CHECK(LiveAllocations == 0);

    ResetScenario(0, 1, 0);
    RunQuery(&Result, &Entities, &Count);
    HOST_CHECK(Result == FALSE);
    HOST_CHECK(DeviceCalls == 1);
    HOST_CHECK(Count == 0xccddeeff);
    HOST_CHECK(Entities == NULL);
    HOST_CHECK(LiveAllocations == 0);

    ResetScenario(8, 0, sizeof(TDIEntityID));
    RunQuery(&Result, &Entities, &Count);
    HOST_CHECK(Result == FALSE);
    HOST_CHECK(DeviceCalls == 4);
    HOST_CHECK(Count == 0xccddeeff);
    HOST_CHECK(Entities == NULL);
    HOST_CHECK(LiveAllocations == 0);
    ReleaseResult(Result, Entities);
    HOST_CHECK(LiveAllocations == 0);

    return HOST_CHECK_DONE();
}
