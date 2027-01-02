/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process and thread creation attributes may not point into kernel memory or contradict each other
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#if defined(_M_IX86)
#define KERNEL_SHARED_DATA 0xFFDF0000UL
#elif defined(_M_ARM)
#define KERNEL_SHARED_DATA 0xFFFF9000UL
#elif defined(_M_AMD64) || defined(_M_ARM64)
#define KERNEL_SHARED_DATA 0xFFFFF78000000000ULL
#endif

#define SPARE_OFFSET 0xF00
#define SPARE_SIZE   0x80

#define LAST_PROCESSOR (sizeof(KAFFINITY) * 8 - 1)

typedef struct _ONE_ATTRIBUTE_LIST
{
    SIZE_T TotalLength;
    PS_ATTRIBUTE Attributes[1];
} ONE_ATTRIBUTE_LIST;

typedef struct _TWO_ATTRIBUTE_LIST
{
    SIZE_T TotalLength;
    PS_ATTRIBUTE Attributes[2];
} TWO_ATTRIBUTE_LIST;

static UCHAR Before[SPARE_SIZE];
static LONG PlacedThreads;

static PVOID KernelSpare(VOID)
{
    return (PVOID)(ULONG_PTR)(KERNEL_SHARED_DATA + SPARE_OFFSET);
}

static const UCHAR *UserSpare(VOID)
{
    return (const UCHAR *)(ULONG_PTR)(MM_SHARED_USER_DATA_VA + SPARE_OFFSET);
}

static VOID Snapshot(VOID)
{
    RtlCopyMemory(Before, UserSpare(), sizeof(Before));
}

static VOID ExpectUntouched(PCSTR What)
{
    ok(RtlCompareMemory(Before, UserSpare(), sizeof(Before)) == sizeof(Before),
       "%s: the kernel wrote into its shared data page\n", What);
}

static ULONG NTAPI ClientIdProc(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 1;
}

static ULONG NTAPI TebAddressProc(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 2;
}

static BOOLEAN ThreadExists(PVOID StartRoutine)
{
    HANDLE Thread = NULL, Next;
    BOOLEAN Found = FALSE;

    while (!Found && NT_SUCCESS(NtGetNextThread(NtCurrentProcess(), Thread, THREAD_QUERY_INFORMATION, 0, 0, &Next)))
    {
        PVOID Start = NULL;

        if (Thread != NULL)
            NtClose(Thread);
        Thread = Next;
        if (NT_SUCCESS(NtQueryInformationThread(Thread, ThreadQuerySetWin32StartAddress, &Start, sizeof(Start),
                                                NULL)))
            Found = (Start == StartRoutine);
    }
    if (Thread != NULL)
        NtClose(Thread);
    return Found;
}

static VOID TestThread(ULONG_PTR Attribute, SIZE_T Size, PVOID StartRoutine, PCSTR What)
{
    ONE_ATTRIBUTE_LIST List;
    HANDLE Thread = NULL;
    NTSTATUS Status;

    RtlZeroMemory(&List, sizeof(List));
    List.TotalLength = sizeof(List);
    List.Attributes[0].Attribute = Attribute;
    List.Attributes[0].Size = Size;
    List.Attributes[0].ValuePtr = KernelSpare();
    Snapshot();
    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), StartRoutine, NULL,
                              THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, 0, 0, (PPS_ATTRIBUTE_LIST)&List);
    ok(Status == STATUS_ACCESS_VIOLATION, "%s: NtCreateThreadEx returned 0x%lx\n", What, Status);
    ok(Thread == NULL, "%s: a thread handle was returned\n", What);
    ok(!ThreadExists(StartRoutine), "%s: a thread was created\n", What);
    ExpectUntouched(What);
    if (Thread != NULL)
    {
        NtTerminateThread(Thread, 0);
        NtClose(Thread);
    }
}

static ULONG NTAPI PlacedProc(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedIncrement(&PlacedThreads);
    return 3;
}

static VOID TestPlacement(PCSTR What, const GROUP_AFFINITY *Affinity, const PROCESSOR_NUMBER *Ideal, NTSTATUS Expected,
                          KAFFINITY ExpectedMask)
{
    TWO_ATTRIBUTE_LIST List;
    PPS_ATTRIBUTE_LIST Attributes = (PPS_ATTRIBUTE_LIST)&List;
    GROUP_AFFINITY Actual;
    LARGE_INTEGER Timeout;
    HANDLE Thread = NULL;
    ULONG Count = 0;
    NTSTATUS Status;

    RtlZeroMemory(&List, sizeof(List));
    if (Affinity != NULL)
    {
        List.Attributes[Count].Attribute = PS_ATTRIBUTE_GROUP_AFFINITY;
        List.Attributes[Count].Size = sizeof(*Affinity);
        List.Attributes[Count++].ValuePtr = (PVOID)Affinity;
    }
    if (Ideal != NULL)
    {
        List.Attributes[Count].Attribute = PS_ATTRIBUTE_IDEAL_PROCESSOR;
        List.Attributes[Count].Size = sizeof(*Ideal);
        List.Attributes[Count++].ValuePtr = (PVOID)Ideal;
    }
    if (Count == 0)
        Attributes = NULL;
    List.TotalLength = FIELD_OFFSET(TWO_ATTRIBUTE_LIST, Attributes) + Count * sizeof(PS_ATTRIBUTE);
    PlacedThreads = 0;
    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), (PVOID)PlacedProc, NULL,
                              NT_SUCCESS(Expected) ? THREAD_CREATE_FLAGS_CREATE_SUSPENDED : 0, 0, 0, 0,
                              Attributes);
    ok(Status == Expected, "%s: NtCreateThreadEx returned 0x%lx, expected 0x%lx\n", What, Status, Expected);
    if (!NT_SUCCESS(Status))
    {
        Timeout.QuadPart = -1000000;
        NtDelayExecution(FALSE, &Timeout);
        ok(Thread == NULL, "%s: a thread handle was returned\n", What);
        ok(PlacedThreads == 0, "%s: the thread runs\n", What);
        return;
    }
    RtlZeroMemory(&Actual, sizeof(Actual));
    Status = NtQueryInformationThread(Thread, ThreadGroupInformation, &Actual, sizeof(Actual), NULL);
    ok(Status == STATUS_SUCCESS, "%s: ThreadGroupInformation returned 0x%lx\n", What, Status);
    ok(Actual.Group == 0, "%s: group %u\n", What, Actual.Group);
    ok(Actual.Mask == ExpectedMask, "%s: affinity 0x%Ix, expected 0x%Ix\n", What, (size_t)Actual.Mask,
       (size_t)ExpectedMask);
    NtResumeThread(Thread, NULL);
    NtWaitForSingleObject(Thread, FALSE, NULL);
    ok(PlacedThreads == 1, "%s: the thread did not run\n", What);
    NtClose(Thread);
}

static VOID TestEmptyList(VOID)
{
    SIZE_T TotalLength = sizeof(SIZE_T);
    HANDLE Process = NULL, Thread = NULL;
    PS_CREATE_INFO Info;
    NTSTATUS Status;

    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), (PVOID)PlacedProc, NULL, 0, 0, 0, 0,
                              (PPS_ATTRIBUTE_LIST)&TotalLength);
    ok(Status == STATUS_INVALID_PARAMETER, "empty list: NtCreateThreadEx returned 0x%lx\n", Status);
    ok(Thread == NULL, "empty list: a thread handle was returned\n");
    if (Thread != NULL)
        NtClose(Thread);

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = sizeof(Info);
    Thread = NULL;
    Status = NtCreateUserProcess(&Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, NtCurrentPeb()->ProcessParameters, &Info,
                                 (PPS_ATTRIBUTE_LIST)&TotalLength);
    ok(Status == STATUS_INVALID_PARAMETER, "empty list: NtCreateUserProcess returned 0x%lx\n", Status);
    ok(Process == NULL && Thread == NULL, "empty list: a process was created\n");
}

static VOID TestPlacements(VOID)
{
    JOBOBJECT_BASIC_LIMIT_INFORMATION Limit;
    HANDLE Job;
    static const GROUP_AFFINITY None = { 0, 0 }, First = { 1, 0 }, Second = { 2, 0 }, Both = { 3, 0 };
    static const GROUP_AFFINITY NoGroup = { 1, MAXUSHORT }, NoneOfNoGroup = { 0, MAXUSHORT };
    static const GROUP_AFFINITY FirstReserved = { 1, 0, { 0, 0, 1 } }, Absent = { (KAFFINITY)1 << LAST_PROCESSOR, 0 };
    static const GROUP_AFFINITY FirstAndAbsent = { ((KAFFINITY)1 << LAST_PROCESSOR) | 1, 0 };
    static const PROCESSOR_NUMBER Zero = { 0, 0 }, One = { 0, 1 }, ZeroOfNoGroup = { MAXUSHORT, 0 };
    static const PROCESSOR_NUMBER AbsentProcessor = { 0, LAST_PROCESSOR }, NoProcessor = { 0, 64 }, ZeroReserved = { 0, 0, 1 };
    PROCESS_BASIC_INFORMATION Basic;
    KAFFINITY All, Confined = 1;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(Status == STATUS_SUCCESS, "ProcessBasicInformation returned 0x%lx\n", Status);
    All = Basic.AffinityMask;

    TestPlacement("no attributes", NULL, NULL, STATUS_SUCCESS, All);
    TestPlacement("ideal processor", NULL, &Zero, STATUS_SUCCESS, All);
    TestPlacement("no processors", &None, NULL, STATUS_SUCCESS, All);
    TestPlacement("no processors, ideal processor", &None, &Zero, STATUS_SUCCESS, All);
    TestPlacement("first", &First, NULL, STATUS_SUCCESS, 1);
    TestPlacement("first of one", &First, &Zero, STATUS_SUCCESS, 1);
    TestPlacement("no such group", &NoGroup, NULL, STATUS_INVALID_PARAMETER, 0);
    TestPlacement("no processors of no such group", &NoneOfNoGroup, NULL, STATUS_INVALID_PARAMETER, 0);
    TestPlacement("no such ideal group", NULL, &ZeroOfNoGroup, STATUS_INVALID_PARAMETER, 0);
    TestPlacement("reserved field of the affinity", &FirstReserved, NULL, STATUS_INVALID_PARAMETER, 0);
    TestPlacement("reserved field of the ideal processor", NULL, &ZeroReserved, STATUS_INVALID_PARAMETER, 0);
    TestPlacement("no such ideal processor", NULL, &NoProcessor, STATUS_INVALID_PARAMETER, 0);
    if ((All >> LAST_PROCESSOR) == 0)
    {
        TestPlacement("absent processor", &Absent, NULL, STATUS_INVALID_PARAMETER, 0);
        TestPlacement("present and absent processor", &FirstAndAbsent, NULL, STATUS_INVALID_PARAMETER, 0);
        TestPlacement("absent ideal processor", NULL, &AbsentProcessor, STATUS_INVALID_PARAMETER, 0);
    }
    if ((All & 3) != 3)
    {
        skip("One processor has no two places\n");
        return;
    }
    TestPlacement("second of one", &Second, &One, STATUS_SUCCESS, 2);
    TestPlacement("second of two", &Both, &One, STATUS_SUCCESS, 3);
    TestPlacement("ideal processor behind the affinity", &First, &One, STATUS_INVALID_PARAMETER_MIX, 0);
    TestPlacement("ideal processor before the affinity", &Second, &Zero, STATUS_INVALID_PARAMETER_MIX, 0);

    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessAffinityMask, &Confined, sizeof(Confined));
    ok(Status == STATUS_SUCCESS, "ProcessAffinityMask returned 0x%lx\n", Status);
    TestPlacement("confined, no attributes", NULL, NULL, STATUS_SUCCESS, 1);
    TestPlacement("confined, ideal processor inside", NULL, &Zero, STATUS_SUCCESS, All);
    TestPlacement("confined, ideal processor outside", NULL, &One, STATUS_SUCCESS, All);
    TestPlacement("confined, no processors", &None, NULL, STATUS_SUCCESS, All);
    TestPlacement("confined, no processors, ideal processor inside", &None, &Zero, STATUS_SUCCESS, All);
    TestPlacement("confined, no processors, ideal processor outside", &None, &One, STATUS_SUCCESS, All);
    TestPlacement("confined, first", &First, NULL, STATUS_SUCCESS, 1);
    TestPlacement("confined, second", &Second, NULL, STATUS_SUCCESS, 2);
    TestPlacement("confined, both", &Both, NULL, STATUS_SUCCESS, 3);
    NtSetInformationProcess(NtCurrentProcess(), ProcessAffinityMask, &All, sizeof(All));

    Job = CreateJobObjectW(NULL, NULL);
    RtlZeroMemory(&Limit, sizeof(Limit));
    Limit.LimitFlags = JOB_OBJECT_LIMIT_AFFINITY;
    Limit.Affinity = 1;
    ok(SetInformationJobObject(Job, JobObjectBasicLimitInformation, &Limit, sizeof(Limit)),
       "SetInformationJobObject failed: %lu\n", GetLastError());
    ok(AssignProcessToJobObject(Job, GetCurrentProcess()), "AssignProcessToJobObject failed: %lu\n", GetLastError());
    TestPlacement("job, no attributes", NULL, NULL, STATUS_SUCCESS, 1);
    TestPlacement("job, ideal processor inside", NULL, &Zero, STATUS_UNSUCCESSFUL, 0);
    TestPlacement("job, ideal processor outside", NULL, &One, STATUS_UNSUCCESSFUL, 0);
    TestPlacement("job, no processors", &None, NULL, STATUS_SUCCESS, 1);
    TestPlacement("job, no processors, ideal processor inside", &None, &Zero, STATUS_SUCCESS, 1);
    TestPlacement("job, no processors, ideal processor outside", &None, &One, STATUS_SUCCESS, 1);
    TestPlacement("job, first", &First, NULL, STATUS_SUCCESS, 1);
    TestPlacement("job, second", &Second, NULL, STATUS_UNSUCCESSFUL, 0);
    TestPlacement("job, both", &Both, NULL, STATUS_UNSUCCESSFUL, 0);
    CloseHandle(Job);
}

static VOID TestProcess(BOOLEAN KernelName)
{
    PCSTR What = KernelName ? "image name" : "image info";
    struct
    {
        SIZE_T TotalLength;
        PS_ATTRIBUTE Attributes[2];
    } List;
    WCHAR Path[MAX_PATH + 4];
    UNICODE_STRING Image;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PS_CREATE_INFO Info;
    SECTION_IMAGE_INFORMATION ImageInfo;
    HANDLE Process = NULL, Thread = NULL;
    WCHAR Copy[MAX_PATH];
    HANDLE Lock;
    NTSTATUS Status;

    GetModuleFileNameW(NULL, Copy, MAX_PATH);
    wcscpy(Path, L"\\??\\");
    GetTempPathW(MAX_PATH, Path + 4);
    StringCchPrintfW(Path + wcslen(Path), _countof(Path) - wcslen(Path), L"psattr%lu%c.exe", GetCurrentProcessId(),
                     KernelName ? L'n' : L'i');
    ok(CopyFileW(Copy, Path + 4, FALSE), "CopyFileW failed: %lu\n", GetLastError());
    Lock = CreateFileW(Path + 4, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    RtlInitUnicodeString(&Image, Path);
    Status = RtlCreateProcessParametersEx(&Parameters, &Image, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                          RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok(Status == STATUS_SUCCESS, "RtlCreateProcessParametersEx returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        CloseHandle(Lock);
        DeleteFileW(Path + 4);
        return;
    }

    RtlZeroMemory(&List, sizeof(List));
    List.TotalLength = sizeof(List);
    List.Attributes[0].Attribute = PS_ATTRIBUTE_IMAGE_NAME;
    List.Attributes[0].Size = KernelName ? SPARE_SIZE : Image.Length;
    List.Attributes[0].ValuePtr = KernelName ? KernelSpare() : Path;
    List.Attributes[1].Attribute = PS_ATTRIBUTE_IMAGE_INFO;
    List.Attributes[1].Size = sizeof(SECTION_IMAGE_INFORMATION);
    List.Attributes[1].ValuePtr = KernelName ? (PVOID)&ImageInfo : KernelSpare();
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = sizeof(Info);
    Snapshot();
    Status = NtCreateUserProcess(&Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &Info,
                                 (PPS_ATTRIBUTE_LIST)&List);
    ok(Status == STATUS_ACCESS_VIOLATION, "%s: NtCreateUserProcess returned 0x%lx\n", What, Status);
    ok(Process == NULL && Thread == NULL, "%s: a process was created\n", What);
    ExpectUntouched(What);
    if (Process != NULL)
    {
        NtTerminateProcess(Process, 0);
        NtClose(Process);
    }
    if (Thread != NULL)
        NtClose(Thread);
    RtlDestroyProcessParameters(Parameters);
    CloseHandle(Lock);
    DeleteFileW(Path + 4);
}

START_TEST(PsAttributeProbe)
{
    if (ProbeIsWow64())
    {
        skip("The kernel's shared data page has no 32-bit address under WoW64\n");
        return;
    }
    TestThread(PS_ATTRIBUTE_CLIENT_ID, sizeof(CLIENT_ID), (PVOID)ClientIdProc, "client id");
    TestThread(PS_ATTRIBUTE_TEB_ADDRESS, sizeof(PVOID), (PVOID)TebAddressProc, "teb address");
    TestProcess(FALSE);
    TestProcess(TRUE);
    TestEmptyList();
    TestPlacements();
}
