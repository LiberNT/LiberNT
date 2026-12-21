/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests NtWriteVirtualMemory and NtReadVirtualMemory on committed memory while physical memory is short
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define PRESSURE_CHUNK (16 * 1024 * 1024)
#define PRESSURE_MAX_CHUNKS 192
#define COPY_SIZE (1024 * 1024)
#define COPY_ROUNDS 256

static PUCHAR PressureChunks[PRESSURE_MAX_CHUNKS];
static UCHAR CopySource[COPY_SIZE];
static UCHAR CopyBack[COPY_SIZE];

static ULONG FillPhysicalMemory(void)
{
    MEMORYSTATUSEX Status = { sizeof(Status) };
    ULONGLONG Target;
    ULONG Count = 0;
    SIZE_T Offset;

    ok(GlobalMemoryStatusEx(&Status), "GlobalMemoryStatusEx failed with %lu\n", GetLastError());
    Target = Status.ullTotalPhys + Status.ullTotalPhys / 2;
    while (Count < PRESSURE_MAX_CHUNKS && (ULONGLONG)Count * PRESSURE_CHUNK < Target)
    {
        PressureChunks[Count] = VirtualAlloc(NULL, PRESSURE_CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (PressureChunks[Count] == NULL)
            break;
        for (Offset = 0; Offset < PRESSURE_CHUNK; Offset += PAGE_SIZE)
            *(volatile ULONG *)(PressureChunks[Count] + Offset) = (ULONG)(Offset ^ Count);
        Count++;
    }

    if (Count >= 2 && Count < PRESSURE_MAX_CHUNKS && (ULONGLONG)Count * PRESSURE_CHUNK < Target)
    {
        /* The commit limit stopped the pressure: leave commit for the target's allocations */
        VirtualFree(PressureChunks[--Count], 0, MEM_RELEASE);
        PressureChunks[Count] = NULL;
        VirtualFree(PressureChunks[--Count], 0, MEM_RELEASE);
        PressureChunks[Count] = NULL;
    }
    trace("%lu MB written of %I64u MB of physical memory\n", Count * (PRESSURE_CHUNK >> 20), Status.ullTotalPhys >> 20);
    return Count;
}

static void FreePhysicalMemory(ULONG Count)
{
    while (Count > 0)
    {
        Count--;
        VirtualFree(PressureChunks[Count], 0, MEM_RELEASE);
        PressureChunks[Count] = NULL;
    }
}

static void Test_CopyUnderPressure(void)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH];
    NTSTATUS WriteStatus = STATUS_SUCCESS, ReadStatus = STATUS_SUCCESS;
    ULONG Round, Chunks, Written = 0, WriteFailures = 0, ReadFailures = 0;
    SIZE_T WriteDone = 0;

    ok(GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) != 0, "GetModuleFileNameW failed with %lu\n", GetLastError());
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }

    Chunks = FillPhysicalMemory();
    for (Round = 0; Round < COPY_ROUNDS; Round++)
    {
        PVOID Base = NULL;
        SIZE_T Size = COPY_SIZE, Done = 0;
        NTSTATUS Status;

        Status = NtAllocateVirtualMemory(ProcessInfo.hProcess, &Base, 0, &Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (Status == STATUS_COMMITMENT_LIMIT)
            break;
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;

        memset(CopySource, (int)Round + 1, sizeof(CopySource));
        Status = NtWriteVirtualMemory(ProcessInfo.hProcess, Base, CopySource, sizeof(CopySource), &Done);
        if (Status != STATUS_SUCCESS || Done != sizeof(CopySource))
        {
            if (WriteFailures++ == 0)
            {
                WriteStatus = Status;
                WriteDone = Done;
            }
            continue;
        }
        Written++;

        Status = NtReadVirtualMemory(ProcessInfo.hProcess, Base, CopyBack, sizeof(CopyBack), &Done);
        if (Status != STATUS_SUCCESS || Done != sizeof(CopyBack) || memcmp(CopyBack, CopySource, sizeof(CopyBack)) != 0)
        {
            if (ReadFailures++ == 0)
                ReadStatus = Status;
        }
    }

    ok(WriteFailures == 0, "%lu of %lu writes failed, the first with 0x%lx after %Iu bytes\n",
       WriteFailures, Round, WriteStatus, (size_t)WriteDone);
    ok(ReadFailures == 0, "%lu of %lu reads failed or differed, the first with 0x%lx\n", ReadFailures, Written, ReadStatus);
    ok(Written != 0, "no write was made\n");

    FreePhysicalMemory(Chunks);
    TerminateProcess(ProcessInfo.hProcess, 0);
    ok(WaitForSingleObject(ProcessInfo.hProcess, 5000) == WAIT_OBJECT_0, "the target did not end\n");
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(NtWriteVirtualMemory)
{
    Test_CopyUnderPressure();
}
