/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process and thread creation attributes may not point into kernel memory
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

typedef struct _ONE_ATTRIBUTE_LIST
{
    SIZE_T TotalLength;
    PS_ATTRIBUTE Attributes[1];
} ONE_ATTRIBUTE_LIST;

static UCHAR Before[SPARE_SIZE];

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
}
