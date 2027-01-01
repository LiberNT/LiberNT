/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a job and a process report about processor groups, and a job about rates and limits it does not have
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define UNTOUCHED 0xCC
#define NO_LENGTH 0xdeadbeef
#define NO_JOB ((HANDLE)(ULONG_PTR)0x7770)

static BOOL Wow64;

static
NTSTATUS
Query(
    HANDLE Job,
    ULONG Class,
    PUCHAR Buffer,
    ULONG Length,
    PULONG Returned)
{
    memset(Buffer, UNTOUCHED, 128);
    *Returned = NO_LENGTH;
    return NtQueryInformationJobObject(Job, Class, Buffer, Length, Returned);
}

static
void
TestUnset(HANDLE Job)
{
    static const struct
    {
        ULONG Class, Length, Other, Wow64Padding;
    } Tests[] =
    {
        { JobObjectNotificationLimitInformation, 48, 56, 4 },
        { JobObjectLimitViolationInformation, 80, 80, 0 },
        { JobObjectCpuRateControlInformation, 8, 8, 0 },
        { JobObjectNetRateControlInformation, 16, 16, 3 },
    };
    DECLSPEC_ALIGN(8) UCHAR Buffer[128];
    ULONG i, j, Length, Written, Returned, Failed;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        /* A failed query leaves the returned length alone, but the 32-bit layer clears it for some classes */
        Failed = (Wow64 && Tests[i].Class != JobObjectCpuRateControlInformation) ? 0 : NO_LENGTH;

        Returned = NO_LENGTH;
        Status = NtQueryInformationJobObject(Job, Tests[i].Class, NULL, Tests[i].Length, &Returned);
        ok(Status == STATUS_ACCESS_VIOLATION, "class %lu, no buffer: %08lx\n", Tests[i].Class, Status);
        if (!Wow64 || Tests[i].Class != JobObjectNetRateControlInformation)
            ok(Returned == NO_LENGTH, "class %lu, no buffer: returned %lx\n", Tests[i].Class, Returned);
        Status = Query(NO_JOB, Tests[i].Class, Buffer, Tests[i].Length, &Returned);
        ok(Status == STATUS_INVALID_HANDLE, "class %lu, no job: %08lx\n", Tests[i].Class, Status);
        ok(Returned == Failed, "class %lu, no job: returned %lx, expected %lx\n", Tests[i].Class, Returned, Failed);

        for (Length = 0; Length <= 81; Length++)
        {
            NTSTATUS Expected = (Length == Tests[i].Length || Length == Tests[i].Other) ? STATUS_SUCCESS : STATUS_INFO_LENGTH_MISMATCH;

            Status = Query(Job, Tests[i].Class, Buffer, Length, &Returned);
            ok(Status == Expected, "class %lu, length %lu: %08lx, expected %08lx\n", Tests[i].Class, Length, Status, Expected);
            ok(Returned == (Expected == STATUS_SUCCESS ? Length : Failed), "class %lu, length %lu: returned %lx\n", Tests[i].Class, Length, Returned);
            if (Status != STATUS_SUCCESS) continue;

            /* A 32-bit process on 64-bit Windows gets the fields without the padding after the last one */
            Written = Length - (Wow64 ? Tests[i].Wow64Padding : 0);
            for (j = 0; j < Written; j++)
                ok(Buffer[j] == 0, "class %lu, length %lu: byte %lu is %02x, expected 0\n", Tests[i].Class, Length, j, Buffer[j]);
            for (; j < sizeof(Buffer); j++)
                ok(Buffer[j] == UNTOUCHED, "class %lu, length %lu: byte %lu is %02x, expected no change\n", Tests[i].Class, Length, j, Buffer[j]);
        }
    }
}

static
void
TestGroups(
    HANDLE Job,
    KAFFINITY Limit)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[128];
    PGROUP_AFFINITY Affinity = (PGROUP_AFFINITY)Buffer;
    ULONG Returned, Count;
    NTSTATUS Status;

    for (Count = 0; Count <= 1; Count++)
    {
        Status = Query(Job, JobObjectGroupInformation, Buffer, Count, &Returned);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "groups, length %lu: %08lx\n", Count, Status);
        ok(Returned == NO_LENGTH, "groups, length %lu: returned %lx\n", Count, Returned);
    }
    Status = Query(Job, JobObjectGroupInformation, Buffer, 3, &Returned);
    ok(Status == STATUS_INVALID_PARAMETER, "groups, odd length: %08lx\n", Status);
    ok(Returned == 3, "groups, odd length: returned %lu\n", Returned);
    Status = Query(Job, JobObjectGroupInformation, Buffer, 4, &Returned);
    ok(Status == STATUS_SUCCESS, "groups: %08lx\n", Status);
    ok(Returned == (Limit ? sizeof(USHORT) : 0), "groups: returned %lu\n", Returned);
    ok(Buffer[0] == (Limit ? 0 : UNTOUCHED) && Buffer[2] == UNTOUCHED, "groups: %02x %02x\n", Buffer[0], Buffer[2]);

    Status = Query(Job, JobObjectGroupInformationEx, Buffer, 0, &Returned);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "affinities, no buffer: %08lx\n", Status);
    ok(Returned == sizeof(GROUP_AFFINITY), "affinities, no buffer: returned %lu\n", Returned);
    Status = NtQueryInformationJobObject(Job, JobObjectGroupInformationEx, NULL, sizeof(GROUP_AFFINITY), &Returned);
    ok(Status == STATUS_ACCESS_VIOLATION, "affinities, no address: %08lx\n", Status);
    Status = Query(NO_JOB, JobObjectGroupInformationEx, Buffer, sizeof(GROUP_AFFINITY), &Returned);
    ok(Status == STATUS_INVALID_HANDLE, "affinities, no job: %08lx\n", Status);
    ok(Returned == NO_LENGTH, "affinities, no job: returned %lx\n", Returned);
    for (Count = 1; Count <= 2; Count++)
    {
        Status = Query(Job, JobObjectGroupInformationEx, Buffer, Count * sizeof(GROUP_AFFINITY), &Returned);
        ok(Status == STATUS_SUCCESS, "affinities: %08lx\n", Status);
        ok(Returned == sizeof(GROUP_AFFINITY), "affinities: returned %lu\n", Returned);
        ok(Affinity->Group == 0, "affinities: group %u\n", Affinity->Group);
        if (Limit)
            ok(Affinity->Mask == Limit, "affinities: mask %Ix, expected %Ix\n", (size_t)Affinity->Mask, (size_t)Limit);
        else
            ok((Affinity->Mask & 1) != 0, "affinities: mask %Ix\n", (size_t)Affinity->Mask);
    }
}

static
void
TestProcess(void)
{
    USHORT Groups[4], Count;
    ULONG Returned = 0xdeadbeef;
    NTSTATUS Status;
    BOOL Result;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, NULL, 0, &Returned);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "process, no buffer: %08lx\n", Status);
    ok(Returned == sizeof(USHORT), "process, no buffer: returned %lu\n", Returned);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, Groups, 1, &Returned);
    ok(Status == STATUS_INVALID_PARAMETER, "process, half a group: %08lx\n", Status);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, Groups, 3, &Returned);
    ok(Status == STATUS_INVALID_PARAMETER, "process, a group and a half: %08lx\n", Status);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, NULL, 1, &Returned);
    ok(Status == STATUS_INVALID_PARAMETER, "process, half a group at no address: %08lx\n", Status);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, (PUCHAR)Groups + 1, 2, &Returned);
    ok(Status == STATUS_DATATYPE_MISALIGNMENT, "process, a group at an odd address: %08lx\n", Status);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, NULL, 2, &Returned);
    ok(Status == STATUS_ACCESS_VIOLATION, "process, a group at no address: %08lx\n", Status);
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessGroupInformation, Groups, 2, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "process, no returned length: %08lx\n", Status);

    Count = 0;
    SetLastError(0xdeadbeef);
    Result = GetProcessGroupAffinity(GetCurrentProcess(), &Count, NULL);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "no room: %d, error %lu\n", Result, GetLastError());
    ok(Count == 1, "no room: count %u\n", Count);
    Count = RTL_NUMBER_OF(Groups);
    Groups[0] = 0xcccc;
    Result = GetProcessGroupAffinity(GetCurrentProcess(), &Count, Groups);
    ok(Result && Count == 1 && Groups[0] == 0, "room: %d, count %u, group %u\n", Result, Count, Groups[0]);
}

START_TEST(JobQueryClasses)
{
    JOBOBJECT_BASIC_LIMIT_INFORMATION Limit = { 0 };
    HANDLE Job = CreateJobObjectW(NULL, NULL);
    NTSTATUS Status;

    ok(Job != NULL, "CreateJobObjectW: %lu\n", GetLastError());
    if (!Job) return;
    ok(IsWow64Process(GetCurrentProcess(), &Wow64), "IsWow64Process: %lu\n", GetLastError());
    TestProcess();
    TestUnset(Job);
    TestGroups(Job, 0);
    Limit.LimitFlags = JOB_OBJECT_LIMIT_AFFINITY;
    Limit.Affinity = 1;
    Status = NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Limit, sizeof(Limit));
    ok(Status == STATUS_SUCCESS, "limit: %08lx\n", Status);
    TestGroups(Job, 1);
    CloseHandle(Job);
}
