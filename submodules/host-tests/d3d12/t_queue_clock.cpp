/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A command queue reports the clock of the engine it runs on, not the processor's
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <strings.h>
#include "../../../dll/directx/wine/d3d12/native12_queue.cpp"

#include <stdio.h>
#include <stdlib.h>

#define ADAPTER 0x40000180u

static int Checks, Failures;
static UINT Queries;
static LONG Held;
static D3DKMT_QUERYCLOCKCALIBRATION Asked;
static NTSTATUS Answer;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

NTSTATUS APIENTRY D3DKMTQueryClockCalibration(D3DKMT_QUERYCLOCKCALIBRATION *Query)
{
    ++Queries;
    CHECK(Held == 0);
    Asked = *Query;
    if (Answer < 0)
        return Answer;
    Query->ClockData.GpuFrequency = 1000000000ull + Query->NodeOrdinal;
    Query->ClockData.GpuClockCounter = 0x123456789abcull + Query->NodeOrdinal;
    Query->ClockData.CpuClockCounter = 0x77665544ull;
    return STATUS_SUCCESS;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { ++Held; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { --Held; }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { ++Held; }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { --Held; }
extern "C" int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                           const char *Function, const int Line, const char *Format, ...) { return 0; }
BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Value) { Value->QuadPart = 10000000; return TRUE; }
BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Value) { Value->QuadPart = 555; return TRUE; }

static void
TestNode(Native12CommandQueue *Queue, UINT Node)
{
    UINT64 Frequency = 0, Gpu = 0, Cpu = 0;

    Queries = 0;
    CHECK(Queue->GetTimestampFrequency(&Frequency) == S_OK);
    CHECK(Queries == 1 && Asked.hAdapter == ADAPTER && Asked.NodeOrdinal == Node && Asked.PhysicalAdapterIndex == 0);
    CHECK(Frequency == 1000000000ull + Node);
    CHECK(Queue->GetClockCalibration(&Gpu, &Cpu) == S_OK);
    CHECK(Queries == 2 && Asked.hAdapter == ADAPTER && Asked.NodeOrdinal == Node && Asked.PhysicalAdapterIndex == 0);
    CHECK(Gpu == 0x123456789abcull + Node);
    CHECK(Cpu == 0x77665544ull);
}

int
main(void)
{
    Native12Device *Device = static_cast<Native12Device *>(calloc(1, sizeof(*Device)));
    Native12CommandQueue *Queue = static_cast<Native12CommandQueue *>(calloc(1, sizeof(*Queue)));
    HANDLE Contexts[D3DDDI_MAX_BROADCAST_CONTEXT] = {};
    UINT64 Frequency = 1, Gpu = 2, Cpu = 3;

    Device->km_adapter = ADAPTER;
    Queue->device = Device;
    TestNode(Queue, 0);
    Queue->AddContext((HANDLE)(ULONG_PTR)0x100, 5);
    TestNode(Queue, 5);
    Queue->AddContext((HANDLE)(ULONG_PTR)0x200, 7);
    TestNode(Queue, 5);

    Queries = 0;
    CHECK(Queue->GetTimestampFrequency(NULL) == E_INVALIDARG);
    CHECK(Queue->GetClockCalibration(NULL, &Cpu) == E_INVALIDARG);
    CHECK(Queue->GetClockCalibration(&Gpu, NULL) == E_INVALIDARG);
    CHECK(Queries == 0);
    Answer = STATUS_DEVICE_NOT_READY;
    CHECK(FAILED(Queue->GetTimestampFrequency(&Frequency)) && Frequency == 1);
    CHECK(FAILED(Queue->GetClockCalibration(&Gpu, &Cpu)) && Gpu == 2 && Cpu == 3);
    CHECK(Queries == 2);
    CHECK(Held == 0);

    Answer = STATUS_SUCCESS;
    Queue->AddContext((HANDLE)(ULONG_PTR)0x300, 9);
    Queue->RemoveContext((HANDLE)(ULONG_PTR)0x200);
    TestNode(Queue, 5);
    Queue->RemoveContext((HANDLE)(ULONG_PTR)0x100);
    CHECK(Queue->WaitContexts(Contexts) == 1 && Contexts[0] == (HANDLE)(ULONG_PTR)0x300);
    TestNode(Queue, 9);
    Queue->RemoveContext((HANDLE)(ULONG_PTR)0x300);
    CHECK(Queue->WaitContexts(Contexts) == 0);
    TestNode(Queue, 9);
    Queue->AddContext((HANDLE)(ULONG_PTR)0x400, 3);
    TestNode(Queue, 3);
    CHECK(Held == 0);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
