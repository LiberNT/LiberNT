/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the NtQueryInformationThread API
 * COPYRIGHT:   Copyright 2020 George Bișoc <george.bisoc@reactos.org>
 *              Copyright 2025-2026 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 */

#include "precomp.h"
#include <internal/ps_i.h>

#define ok_wchar(x, y) ok_hex((unsigned)(unsigned short)(x), (unsigned)(unsigned short)(y))

#define ok_nwstr(str1, str2, count) \
    ok(wcsncmp((PWCHAR)(str1), (PWCHAR)(str2), (count)) == 0, \
       "Wrong string. Expected '%.*ls', got '%.*ls'\n", (int)(count), (str1), (int)(count), (str2))

static
void
Test_ThreadBasicInformationClass(void)
{
    NTSTATUS Status;
    PTHREAD_BASIC_INFORMATION ThreadInfoBasic;
    ULONG ReturnedLength;

    ThreadInfoBasic = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(THREAD_BASIC_INFORMATION));
    if (!ThreadInfoBasic)
    {
        skip("Failed to allocate memory for THREAD_BASIC_INFORMATION!\n");
        return;
    }

    /* Everything is NULL */
    Status = NtQueryInformationThread(NULL,
                                      ThreadBasicInformation,
                                      NULL,
                                      0,
                                      NULL);
    ok_hex(Status, ProbeIsWow64() ? STATUS_INVALID_PARAMETER : STATUS_INFO_LENGTH_MISMATCH);

    /* Don't give a valid thread handle */
    Status = NtQueryInformationThread(NULL,
                                      ThreadBasicInformation,
                                      ThreadInfoBasic,
                                      sizeof(THREAD_BASIC_INFORMATION),
                                      NULL);
    ok_hex(Status, STATUS_INVALID_HANDLE);

    /* The information length is incorrect */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      ThreadInfoBasic,
                                      0,
                                      NULL);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* Don't query anything from the function */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      NULL,
                                      sizeof(THREAD_BASIC_INFORMATION),
                                      NULL);
    ok_hex(Status, ProbeIsWow64() ? STATUS_INVALID_PARAMETER : STATUS_ACCESS_VIOLATION);

    /* The buffer is misaligned and length information is wrong */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      (PVOID)1,
                                      0,
                                      NULL);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The buffer is misaligned */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      (PVOID)1,
                                      sizeof(THREAD_BASIC_INFORMATION),
                                      NULL);
    ok_hex(Status, ProbeIsWow64() ? STATUS_ACCESS_VIOLATION : STATUS_DATATYPE_MISALIGNMENT);

    /* The buffer is misaligned, try with an alignment size of 2 */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      (PVOID)2,
                                      sizeof(THREAD_BASIC_INFORMATION),
                                      NULL);
    ok_hex(Status, ProbeIsWow64() ? STATUS_ACCESS_VIOLATION : STATUS_DATATYPE_MISALIGNMENT);

    /* Query the basic information we need from the thread */
    Status = NtQueryInformationThread(GetCurrentThread(),
                                      ThreadBasicInformation,
                                      ThreadInfoBasic,
                                      sizeof(THREAD_BASIC_INFORMATION),
                                      &ReturnedLength);
    ok_hex(Status, STATUS_SUCCESS);
    ok(ReturnedLength != 0, "The size of the buffer pointed by ThreadInformation shouldn't be 0!\n");

    /* Output the thread basic information details */
    trace("ReturnedLength = %lu\n", ReturnedLength);
    trace("ThreadInfoBasic->ExitStatus = 0x%08lx\n", ThreadInfoBasic->ExitStatus);
    trace("ThreadInfoBasic->TebBaseAddress = %p\n", ThreadInfoBasic->TebBaseAddress);
    trace("ThreadInfoBasic->ClientId.UniqueProcess = %p\n", ThreadInfoBasic->ClientId.UniqueProcess);
    trace("ThreadInfoBasic->ClientId.UniqueThread = %p\n", ThreadInfoBasic->ClientId.UniqueThread);
    trace("ThreadInfoBasic->AffinityMask = %Iu\n", (size_t)ThreadInfoBasic->AffinityMask);
    trace("ThreadInfoBasic->Priority = %li\n", ThreadInfoBasic->Priority);
    trace("ThreadInfoBasic->BasePriority = %li\n", ThreadInfoBasic->BasePriority);

    HeapFree(GetProcessHeap(), 0, ThreadInfoBasic);
}

/**
 * @brief
 * Dummy thread used by the Test_ThreadHideFromDebuggerClass()
 * and the Test_ThreadNameInformation() API tests.
 *
 * @param[in]   Parameter
 * Handle to an event that tells the thread to terminate itself when signaled.
 **/
static ULONG
NTAPI
DummyThread(
    _In_ PVOID Parameter)
{
    HANDLE hWaitEvent = (HANDLE)Parameter;
    NTSTATUS Status;

    /* Indefinitely wait for the kill signal */
    Status = NtWaitForSingleObject(hWaitEvent, FALSE, NULL);
    ASSERT(NT_SUCCESS(Status));

    NtTerminateThread(NtCurrentThread(), Status);
    return Status;
}

static
void
Test_ThreadHideFromDebuggerClass(void)
{
    NTSTATUS Status;
    HANDLE hWaitEvent = NULL, hThread = NULL;
    BOOLEAN IsThreadHidden;
    ULONG UlongData;
    ULONG MisalignedStorage[2];
    PBOOLEAN Misaligned = (PBOOLEAN)MisalignedStorage + 1;
    BOOL IsWow64 = FALSE;

    if (GetNTVersion() < _WIN32_WINNT_VISTA)
    {
        skip("Skipping test as NtQueryInformationThread(ThreadHideFromDebugger) isn't supported prior to Vista\n");
        return;
    }
    IsWow64Process(GetCurrentProcess(), &IsWow64);

    Status = NtCreateEvent(&hWaitEvent,
                           EVENT_ALL_ACCESS,
                           NULL,
                           NotificationEvent,
                           FALSE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(hWaitEvent != NULL, "Expected not NULL, got NULL\n");
    if (!NT_SUCCESS(Status))
    {
        skip("Could not create the stop event! (Status 0x%08lx)\n", Status);
        goto Quit;
    }

    /* Create the dummy thread and wait for it to start up */
    Status = RtlCreateUserThread(NtCurrentProcess(),
                                 NULL,
                                 FALSE,
                                 0,
                                 0,
                                 0,
                                 DummyThread,
                                 (PVOID)hWaitEvent,
                                 &hThread,
                                 NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(hThread != NULL, "Expected not NULL, got NULL\n");
    if (!NT_SUCCESS(Status))
    {
        skip("Failed to create the dummy thread (Status 0x%08lx)\n", Status);
        goto Quit;
    }


    /* Verify that the thread is debuggable by default */
    IsThreadHidden = 0xCC;
    Status = NtQueryInformationThread(hThread,
                                      ThreadHideFromDebugger,
                                      &IsThreadHidden,
                                      sizeof(IsThreadHidden),
                                      NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_bool_false(IsThreadHidden, "IsThreadHidden is");

    /* Make the thread hidden from the debugger -- The wrong way (1) */
    *Misaligned = TRUE;
    Status = NtSetInformationThread(hThread,
                                    ThreadHideFromDebugger,
                                    Misaligned,
                                    sizeof(*Misaligned));
    ok_ntstatus(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* The thread is still debuggable */
    IsThreadHidden = 0xCC;
    Status = NtQueryInformationThread(hThread,
                                      ThreadHideFromDebugger,
                                      &IsThreadHidden,
                                      sizeof(IsThreadHidden),
                                      NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_bool_false(IsThreadHidden, "IsThreadHidden is");

    /* Make the thread hidden from the debugger -- The wrong way (2) */
    UlongData = TRUE;
    Status = NtSetInformationThread(hThread,
                                    ThreadHideFromDebugger,
                                    &UlongData,
                                    sizeof(UlongData));
    ok_ntstatus(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The thread is still debuggable */
    IsThreadHidden = 0xCC;
    Status = NtQueryInformationThread(hThread,
                                      ThreadHideFromDebugger,
                                      &IsThreadHidden,
                                      sizeof(IsThreadHidden),
                                      NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_bool_false(IsThreadHidden, "IsThreadHidden is");

    /* Make the thread hidden from the debugger -- The wrong way (3) */
    UlongData = TRUE;
    Status = NtSetInformationThread(hThread,
                                    ThreadHideFromDebugger,
                                    &UlongData,
                                    sizeof(BOOLEAN));
    ok_ntstatus(Status, STATUS_INFO_LENGTH_MISMATCH);

    /* The thread is still debuggable */
    IsThreadHidden = 0xCC;
    Status = NtQueryInformationThread(hThread,
                                      ThreadHideFromDebugger,
                                      &IsThreadHidden,
                                      sizeof(IsThreadHidden),
                                      NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_bool_false(IsThreadHidden, "IsThreadHidden is");

    /* Make the thread hidden from the debugger -- This way works! */
    Status = NtSetInformationThread(hThread,
                                    ThreadHideFromDebugger,
                                    NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);

    /* Verify that the thread is now hidden from the debugger */
    IsThreadHidden = 0xCC;
    Status = NtQueryInformationThread(hThread,
                                      ThreadHideFromDebugger,
                                      &IsThreadHidden,
                                      sizeof(IsThreadHidden),
                                      NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_bool_true(IsThreadHidden, "IsThreadHidden is");


    /* Send the kill signal and wait for the thread to terminate */
    NtSetEvent(hWaitEvent, NULL);
    NtWaitForSingleObject(hThread, FALSE, NULL);
    /* Close the thread */
    NtTerminateThread(hThread, STATUS_SUCCESS);
    NtClose(hThread);
Quit:
    /* Close the event */
    if (hWaitEvent)
        NtClose(hWaitEvent);
}

static
void
Test_ThreadQueryAlignmentProbe(void)
{
    ULONG InfoClass;

    /* Iterate over the process info classes and begin the tests */
    for (InfoClass = 0; InfoClass < _countof(PsThreadInfoClass); InfoClass++)
    {
        /* The buffer is misaligned */
        QuerySetThreadValidator(QUERY,
                                InfoClass,
                                (PVOID)(ULONG_PTR)1,
                                PsThreadInfoClass[InfoClass].RequiredSizeQUERY,
                                STATUS_DATATYPE_MISALIGNMENT);

        /* We query an invalid buffer address */
        QuerySetThreadValidator(QUERY,
                                InfoClass,
                                (PVOID)(ULONG_PTR)PsThreadInfoClass[InfoClass].AlignmentQUERY,
                                PsThreadInfoClass[InfoClass].RequiredSizeQUERY,
                                STATUS_ACCESS_VIOLATION);

        /* The information length is wrong */
        QuerySetThreadValidator(QUERY,
                                InfoClass,
                                (PVOID)(ULONG_PTR)PsThreadInfoClass[InfoClass].AlignmentQUERY,
                                PsThreadInfoClass[InfoClass].RequiredSizeQUERY - 1,
                                STATUS_INFO_LENGTH_MISMATCH);
    }
}

/**
 * @brief   An NT-equivalent of kernel32!GetThreadDescription().
 **/
static NTSTATUS
ntGetThreadName(
    _In_ HANDLE hThread,
    _Outptr_ PTHREAD_NAME_INFORMATION* ppThreadNameInfo,
    _Out_ PULONG pLength,
    _In_ UCHAR Fill)
{
    PTHREAD_NAME_INFORMATION NameInfo = NULL;
    PVOID ptr;
    NTSTATUS Status;
    ULONG Length;

    *ppThreadNameInfo = NULL;
    *pLength = 0;

    /* Since there may be concurrent SetThreadDescription() invocations being
     * executed, we need to loop over the buffer allocation size until we can
     * successfully capture the thread name. */
    Length = 0;
    Status = NtQueryInformationThread(hThread, ThreadNameInformation, NULL, 0, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return Status;

    /* Loop again only if we get buffer-too-small types of errors;
     * otherwise, break the loop: any error will be handled below. */
    while (Status == STATUS_INFO_LENGTH_MISMATCH ||
           Status == STATUS_BUFFER_TOO_SMALL)
    {
        /* (Re-)allocate the information buffer */
        ptr = (NameInfo ? RtlReAllocateHeap(RtlGetProcessHeap(), 0, NameInfo, Length)
                        : RtlAllocateHeap(RtlGetProcessHeap(), 0, Length));
        if (!ptr)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        RtlFillMemory(ptr, Length, Fill);
        NameInfo = ptr;
        Status = NtQueryInformationThread(hThread, ThreadNameInformation,
                                          NameInfo, Length, &Length);
        // Status should be STATUS_SUCCESS, unless concurrent SetThreadDescription() happens.
    }
    if (NT_SUCCESS(Status))
    {
        *ppThreadNameInfo = NameInfo;
        *pLength = Length;
    }
    else
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, NameInfo);
    }

    return Status;
}

static void
DoThreadNameTest(
    _In_ UINT i,
    _In_ HANDLE hThread,
    _In_opt_ PCWSTR TestName)
{
    BOOL bEmptyName = ((TestName == (PCWSTR)(ULONG_PTR)-1) || !TestName || !*TestName);
    ULONG ExpectedNameLength = (ULONG)(bEmptyName ? 0 : wcslen(TestName) * sizeof(WCHAR));
    ULONG ExpectedLength = sizeof(UNICODE_STRING) + ExpectedNameLength;

    NTSTATUS Status;
    ULONG Length;
    PTHREAD_NAME_INFORMATION pNameInfo;
    /* IMPORTANT REMARK: The fixed Buffer is made large enough
     * to hold all the TestName's being tested in this file. */
    struct { THREAD_NAME_INFORMATION Info; WCHAR Buffer[MAX_PATH]; } NameInfo;

    ASSERT(sizeof(NameInfo.Buffer) >= ExpectedNameLength);

    winetest_push_context("Test %u", i);

    /* Set a new thread name only if it's not '-1'; otherwise we
     * just query the existing name without setting it before. */
    if (TestName != (PCWSTR)(ULONG_PTR)-1)
    {
        /* Set a non-empty thread name, to reset it to something different
         * from the previous case and distinguish with the next one. */
        RtlFillMemory(&NameInfo, sizeof(NameInfo), 0xEF);
        NameInfo.Info.ThreadName.Length = NameInfo.Info.ThreadName.MaximumLength = sizeof(NameInfo.Buffer);
        NameInfo.Info.ThreadName.Buffer = NameInfo.Buffer;
        Status = NtSetInformationThread(hThread, ThreadNameInformation,
                                        &NameInfo.Info, sizeof(NameInfo.Info));
        ok_ntstatus(Status, STATUS_SUCCESS);

        /* Now set the thread name to be tested */
        RtlFillMemory(&NameInfo, sizeof(NameInfo), 0xAB);
        RtlInitUnicodeString(&NameInfo.Info.ThreadName, TestName);
        Status = NtSetInformationThread(hThread, ThreadNameInformation,
                                        &NameInfo.Info, sizeof(NameInfo.Info));
        ok_ntstatus(Status, STATUS_SUCCESS);
    }

    /* Verify that ThreadNameInformation call with NULL buffer returns the expected length */
    Length = 0;
    Status = NtQueryInformationThread(hThread, ThreadNameInformation, NULL, 0, &Length);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_long(Length, ExpectedLength);

    pNameInfo = &NameInfo.Info;

    /* Test ThreadNameInformation call with minimally-sized buffer */
    RtlFillMemory(&NameInfo, sizeof(NameInfo), 0xAB);
    Length = 0;
    Status = NtQueryInformationThread(hThread, ThreadNameInformation,
                                      pNameInfo, sizeof(*pNameInfo), &Length);
    if (bEmptyName)
    {
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok_long(Length, ExpectedLength); // == sizeof(UNICODE_STRING);
        ok_long((ULONG)pNameInfo->ThreadName.Length, 0);
    }
    else
    {
        ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
        ok_long(Length, ExpectedLength); // == sizeof(UNICODE_STRING) + ExpectedNameLength;
        ok_long((ULONG)pNameInfo->ThreadName.Length, 0xABAB);
    }
    ok_long((ULONG)pNameInfo->ThreadName.MaximumLength, (ULONG)pNameInfo->ThreadName.Length);
    if (bEmptyName)
    {
        ok(pNameInfo->ThreadName.Buffer == NULL || /* ReactOS will set the Buffer to NULL */
           /* All Win10+ versions erroneously point the Buffer past the end of the data */
           broken(pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1)),
           "Expected NULL pointer, got 0x%p\n", pNameInfo->ThreadName.Buffer);
        /* NOTE: pNameInfo->ThreadName.Buffer[0] is invalid */
    }
    else
    {
        ok_ptr(pNameInfo->ThreadName.Buffer, (PVOID)(ULONG_PTR)0xABABABABABABABABULL);
    }

    RtlFillMemory(&NameInfo, sizeof(NameInfo), 0xAB);
    Length = 0;
    if (bEmptyName)
    {
        /* Retest the same with a slightly-larger buffer */
        Status = NtQueryInformationThread(hThread, ThreadNameInformation,
                                          &NameInfo,
                                          sizeof(UNICODE_STRING) + sizeof(UNICODE_NULL),
                                          &Length);
    }
    else
    {
        /* Test direct ThreadNameInformation call with correctly-sized buffer */
        Status = NtQueryInformationThread(hThread, ThreadNameInformation,
                                          &NameInfo,
                                          ExpectedLength,
                                          &Length);
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Length, ExpectedLength);
    ok_long((ULONG)pNameInfo->ThreadName.Length, ExpectedNameLength);
    ok_long((ULONG)pNameInfo->ThreadName.MaximumLength, (ULONG)pNameInfo->ThreadName.Length);
    if (bEmptyName)
    {
        ok(pNameInfo->ThreadName.Buffer == NULL || /* ReactOS will set the Buffer to NULL */
           /* All Win10+ versions erroneously point the Buffer past the end of the data */
           broken(pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1)),
           "Expected NULL pointer, got 0x%p\n", pNameInfo->ThreadName.Buffer);

        /* NOTE: pNameInfo->ThreadName.Buffer[0] should be invalid, but let's
         * check past it to see what data there is (in the "broken" Windows case). */
        if (pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1))
            ok_wchar(pNameInfo->ThreadName.Buffer[0], 0xABAB);
    }
    else
    {
        ok_ptr(pNameInfo->ThreadName.Buffer, (PVOID)(&pNameInfo->ThreadName + 1));
        if (pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1))
            ok_nwstr(pNameInfo->ThreadName.Buffer, TestName, ExpectedNameLength / sizeof(WCHAR));
        else
            skip("pNameInfo->ThreadName.Buffer is invalid (0x%p)\n", pNameInfo->ThreadName.Buffer);
    }

    /* Test ThreadNameInformation with dynamically allocated buffer */
    pNameInfo = NULL;
    Length = 0;
    Status = ntGetThreadName(hThread, &pNameInfo, &Length, 0xCD);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Length, ExpectedLength);
    ok(pNameInfo != NULL, "Expected not NULL, got NULL\n");
    if (pNameInfo)
    {
        ok_long((ULONG)pNameInfo->ThreadName.Length, ExpectedNameLength);
        ok_long((ULONG)pNameInfo->ThreadName.MaximumLength, (ULONG)pNameInfo->ThreadName.Length);
        if (bEmptyName)
        {
            ok(pNameInfo->ThreadName.Buffer == NULL || /* ReactOS will set the Buffer to NULL */
               /* All Win10+ versions erroneously point the Buffer past the end of the data */
               broken(pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1)),
               "Expected NULL pointer, got 0x%p\n", pNameInfo->ThreadName.Buffer);
            /* NOTE: pNameInfo->ThreadName.Buffer[0] is invalid */
        }
        else
        {
            ok_ptr(pNameInfo->ThreadName.Buffer, (PVOID)(&pNameInfo->ThreadName + 1));
            if (pNameInfo->ThreadName.Buffer == (PVOID)(&pNameInfo->ThreadName + 1))
                ok_nwstr(pNameInfo->ThreadName.Buffer, TestName, ExpectedNameLength / sizeof(WCHAR));
            else
                skip("pNameInfo->ThreadName.Buffer is invalid (0x%p)\n", pNameInfo->ThreadName.Buffer);
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, pNameInfo);
    }
    else
    {
        skip("pNameInfo is NULL\n");
    }

    winetest_pop_context();
}

static
void
Test_ThreadNameInformation(void)
{
    ULONG NTDDIVersion;
    NTSTATUS Status;
    HANDLE hWaitEvent = NULL, hThread = NULL;

    OSVERSIONINFOEXW osVerInfo;
    osVerInfo.dwOSVersionInfoSize = sizeof(osVerInfo);
    GetVersionExW((LPOSVERSIONINFOW)&osVerInfo);
    trace("osVerInfo: %lu.%lu.%lu ('%S')\n",
          osVerInfo.dwMajorVersion,
          osVerInfo.dwMinorVersion,
          osVerInfo.dwBuildNumber,
          osVerInfo.szCSDVersion);

    NTDDIVersion = GetNTDDIVersion();
    trace("NTDDIVersion: 0x%08lx\n", NTDDIVersion);
    if (NTDDIVersion < NTDDI_WIN10_RS1)
    {
        trace("Running %s on NT %lu.%lu(.%lu), it may not work!\n",
              __FUNCTION__,
              (NTDDIVersion & 0xFF000000) >> 24,
              (NTDDIVersion & 0x00FF0000) >> 16,
              (NTDDIVersion & 0x000000FF));
    }

    Status = NtCreateEvent(&hWaitEvent,
                           EVENT_ALL_ACCESS,
                           NULL,
                           NotificationEvent,
                           FALSE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(hWaitEvent != NULL, "Expected not NULL, got NULL\n");
    if (!NT_SUCCESS(Status))
    {
        skip("Could not create the stop event! (Status 0x%08lx)\n", Status);
        goto Quit;
    }

    /* Create the dummy thread and wait for it to start up */
    Status = RtlCreateUserThread(NtCurrentProcess(),
                                 NULL,
                                 FALSE,
                                 0,
                                 0,
                                 0,
                                 DummyThread,
                                 (PVOID)hWaitEvent,
                                 &hThread,
                                 NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(hThread != NULL, "Expected not NULL, got NULL\n");
    if (!NT_SUCCESS(Status))
    {
        skip("Failed to create the dummy thread (Status 0x%08lx)\n", Status);
        goto Quit;
    }

    /* EXPECTATION: Initial thread name is empty. */
    DoThreadNameTest(1, hThread, (PCWSTR)(ULONG_PTR)-1);

    /* Set a non-empty thread name.
     * EXPECTATION: Thread name is what we have set. */
    DoThreadNameTest(2, hThread, L"Hello World!");

    /* Set an empty-string thread name.
     * EXPECTATION: Thread name is empty. */
    DoThreadNameTest(3, hThread, L"");

    /* Set a NULL-pointer empty-string thread name.
     * EXPECTATION: Thread name is empty. */
    DoThreadNameTest(4, hThread, NULL);

    /* Send the kill signal and wait for the thread to terminate */
    NtSetEvent(hWaitEvent, NULL);
    NtWaitForSingleObject(hThread, FALSE, NULL);
    /* Close the thread */
    NtTerminateThread(hThread, STATUS_SUCCESS);
    NtClose(hThread);
Quit:
    /* Close the event */
    if (hWaitEvent)
        NtClose(hWaitEvent);
}

static
DWORD
WINAPI
ShortSpinThread(PVOID Parameter)
{
    LARGE_INTEGER Frequency, Start, Now;

    UNREFERENCED_PARAMETER(Parameter);
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    do
    {
        QueryPerformanceCounter(&Now);
    } while (Now.QuadPart - Start.QuadPart < Frequency.QuadPart / 1000);

    return 0;
}

static
void
Test_ThreadCycleTimeShortRun(void)
{
    THREAD_CYCLE_TIME_INFORMATION Information;
    NTSTATUS Status;
    HANDLE hThread;
    ULONG i;

    for (i = 0; i < 8; i++)
    {
        hThread = CreateThread(NULL, 0, ShortSpinThread, NULL, 0, NULL);
        ok(hThread != NULL, "CreateThread failed with error %lu\n", GetLastError());
        if (!hThread)
            return;

        ok_long(WaitForSingleObject(hThread, 10000), WAIT_OBJECT_0);
        RtlZeroMemory(&Information, sizeof(Information));
        Status = NtQueryInformationThread(hThread, ThreadCycleTime, &Information, sizeof(Information), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Information.AccumulatedCycles != 0, "Run %lu: a thread that ran for 1 ms has no cycles\n", i);
        CloseHandle(hThread);
    }
}

static volatile LONG CycleSpinState;
static volatile LONG CycleSpinProgress;

static
DWORD
WINAPI
CycleSpinThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedExchange(&CycleSpinState, 1);
    while (CycleSpinState == 1)
        InterlockedIncrement(&CycleSpinProgress);
    return 0;
}

static
void
Test_ThreadCycleTimeRunning(void)
{
    THREAD_CYCLE_TIME_INFORMATION Before, After;
    LARGE_INTEGER Frequency, Start, Now;
    ULONG i, Changed = 0, Sampled = 0;
    LONG Progress;
    SYSTEM_INFO SystemInfo;
    NTSTATUS Status;
    HANDLE hThread;

    QueryPerformanceFrequency(&Frequency);
    Status = NtQueryInformationThread(NtCurrentThread(), ThreadCycleTime, &Before, sizeof(Before), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    QueryPerformanceCounter(&Start);
    do
    {
        QueryPerformanceCounter(&Now);
    } while (Now.QuadPart - Start.QuadPart < Frequency.QuadPart / 1000);
    Status = NtQueryInformationThread(NtCurrentThread(), ThreadCycleTime, &After, sizeof(After), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(After.AccumulatedCycles > Before.AccumulatedCycles,
       "1 ms of running left the calling thread at %I64u cycles\n", After.AccumulatedCycles);
    ok(After.CurrentCycleCount > Before.CurrentCycleCount, "cycle stamp went from %I64u to %I64u\n",
       Before.CurrentCycleCount, After.CurrentCycleCount);

    GetSystemInfo(&SystemInfo);
    if (SystemInfo.dwNumberOfProcessors < 2)
    {
        skip("a running thread needs a processor of its own\n");
        return;
    }

    CycleSpinState = 0;
    hThread = CreateThread(NULL, 0, CycleSpinThread, NULL, 0, NULL);
    ok(hThread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (!hThread)
        return;
    while (CycleSpinState == 0)
        YieldProcessor();

    Status = NtQueryInformationThread(hThread, ThreadCycleTime, &Before, sizeof(Before), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (i = 0; i < 200; i++)
    {
        /* Processors that share one host core run in turns: a query counts once the thread has run since the last one */
        Progress = CycleSpinProgress;
        QueryPerformanceCounter(&Start);
        do
        {
            QueryPerformanceCounter(&Now);
        } while (Now.QuadPart - Start.QuadPart < Frequency.QuadPart / 10000 ||
                 (CycleSpinProgress == Progress && Now.QuadPart - Start.QuadPart < Frequency.QuadPart / 4));
        if (CycleSpinProgress == Progress)
            continue;
        Sampled++;
        Status = NtQueryInformationThread(hThread, ThreadCycleTime, &After, sizeof(After), NULL);
        if (!NT_SUCCESS(Status))
            break;
        if (After.AccumulatedCycles > Before.AccumulatedCycles)
            Changed++;
        Before = After;
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Sampled >= 180, "the thread ran before only %lu of 200 queries\n", Sampled);
    ok(Changed >= Sampled - Sampled / 10, "the cycles of a running thread grew in %lu of %lu queries\n", Changed, Sampled);

    InterlockedExchange(&CycleSpinState, 2);
    ok_long(WaitForSingleObject(hThread, 10000), WAIT_OBJECT_0);
    CloseHandle(hThread);
}

typedef struct _TEST_DESCRIPTOR_ENTRY
{
    ULONG Selector;
    LDT_ENTRY Descriptor;
} TEST_DESCRIPTOR_ENTRY;

static
NTSTATUS
QueryDescriptor(
    _In_ ULONG Selector,
    _In_ ULONG Length,
    _Out_ TEST_DESCRIPTOR_ENTRY *Entry,
    _Out_ PULONG ReturnLength)
{
    memset(Entry, 0x11, sizeof(*Entry));
    Entry->Selector = Selector;
    *ReturnLength = 0xdeadbeef;
    return NtQueryInformationThread(NtCurrentThread(), ThreadDescriptorTableEntry, Entry, Length, ReturnLength);
}

#if defined(_M_IX86) || defined(_M_AMD64)
static
void
CheckFlatDescriptor(
    _In_ const LDT_ENTRY *Entry,
    _In_ ULONG Type,
    _In_ PCSTR Name)
{
    ULONG Base = Entry->BaseLow | (Entry->HighWord.Bits.BaseMid << 16) | (Entry->HighWord.Bits.BaseHi << 24);
    ULONG Limit = Entry->LimitLow | (Entry->HighWord.Bits.LimitHi << 16);

    ok(Base == 0, "%s base %#lx\n", Name, Base);
    ok(Limit == 0xfffff, "%s limit %#lx\n", Name, Limit);
    ok((Entry->HighWord.Bits.Type & ~1) == Type, "%s type %#x\n", Name, Entry->HighWord.Bits.Type);
    ok(Entry->HighWord.Bits.Dpl == 3, "%s DPL %u\n", Name, Entry->HighWord.Bits.Dpl);
    ok(Entry->HighWord.Bits.Pres == 1, "%s present %u\n", Name, Entry->HighWord.Bits.Pres);
    ok(Entry->HighWord.Bits.Default_Big == 1, "%s default size %u\n", Name, Entry->HighWord.Bits.Default_Big);
    ok(Entry->HighWord.Bits.Granularity == 1, "%s granularity %u\n", Name, Entry->HighWord.Bits.Granularity);
}
#endif

static
void
Test_ThreadDescriptorTableEntry(void)
{
    static const ULONG Selectors[] = { 0, 3, 0x1b, 0x23, 0x3b, 0x123, 0xdeadbeef };
    TEST_DESCRIPTOR_ENTRY Entry;
    ULONG ReturnLength, i;
#if defined(_M_IX86) || defined(_M_AMD64)
    ULONG Base, Limit;
    CONTEXT Context;
#endif
    NTSTATUS Status;

    if (sizeof(PVOID) == sizeof(ULONG64))
    {
        /* Only an x86 thread has a descriptor table, so the class is not implemented for any selector or length */
        for (i = 0; i < _countof(Selectors); i++)
        {
            Status = QueryDescriptor(Selectors[i], sizeof(Entry), &Entry, &ReturnLength);
            ok(Status == STATUS_NOT_IMPLEMENTED, "selector %#lx: status %#lx\n", Selectors[i], Status);
            ok(ReturnLength == 0xdeadbeef, "selector %#lx: return length %#lx\n", Selectors[i], ReturnLength);
            ok(*(PULONG)&Entry.Descriptor == 0x11111111, "selector %#lx: descriptor written\n", Selectors[i]);
        }
        Status = QueryDescriptor(0x23, sizeof(Entry) - 1, &Entry, &ReturnLength);
        ok_ntstatus(Status, STATUS_NOT_IMPLEMENTED);
        Status = QueryDescriptor(0x23, 0, &Entry, &ReturnLength);
        ok_ntstatus(Status, STATUS_NOT_IMPLEMENTED);
        return;
    }

#if defined(_M_IX86) || defined(_M_AMD64)
    if (ProbeIsWow64())
    {
        skip("WoW64 answers the class from the 32-bit context\n");
        return;
    }

    memset(&Context, 0, sizeof(Context));
    Context.ContextFlags = CONTEXT_SEGMENTS | CONTEXT_CONTROL;
    ok(GetThreadContext(GetCurrentThread(), &Context), "GetThreadContext failed: %lu\n", GetLastError());

    Status = QueryDescriptor(Context.SegDs, sizeof(Entry) - 1, &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_INFO_LENGTH_MISMATCH);

    Status = QueryDescriptor(0, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(*(PULONG)&Entry.Descriptor == 0 && *((PULONG)&Entry.Descriptor + 1) == 0, "the null selector has a descriptor\n");
    Status = QueryDescriptor(3, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Status = QueryDescriptor(Context.SegCs, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(ReturnLength, sizeof(LDT_ENTRY));
    CheckFlatDescriptor(&Entry.Descriptor, 0x1a, "code");

    Status = QueryDescriptor(Context.SegDs, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckFlatDescriptor(&Entry.Descriptor, 0x12, "data");
    Status = QueryDescriptor(Context.SegDs & ~3, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckFlatDescriptor(&Entry.Descriptor, 0x12, "data at ring 0");

    Status = QueryDescriptor(Context.SegFs, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Base = Entry.Descriptor.BaseLow | (Entry.Descriptor.HighWord.Bits.BaseMid << 16) | (Entry.Descriptor.HighWord.Bits.BaseHi << 24);
    Limit = Entry.Descriptor.LimitLow | (Entry.Descriptor.HighWord.Bits.LimitHi << 16);
    ok(Base == (ULONG)(ULONG_PTR)NtCurrentTeb(), "TEB descriptor base %#lx, TEB %p\n", Base, NtCurrentTeb());
    ok(Limit == 0xfff || Limit == 0x4000, "TEB descriptor limit %#lx\n", Limit);
    ok((Entry.Descriptor.HighWord.Bits.Type & ~1) == 0x12, "TEB descriptor type %#x\n", Entry.Descriptor.HighWord.Bits.Type);
    ok(Entry.Descriptor.HighWord.Bits.Dpl == 3, "TEB descriptor DPL %u\n", Entry.Descriptor.HighWord.Bits.Dpl);
    ok(Entry.Descriptor.HighWord.Bits.Granularity == 0, "TEB descriptor granularity %u\n", Entry.Descriptor.HighWord.Bits.Granularity);

    /* A selector of the local table fails without one; one past the global table faults */
    Status = QueryDescriptor(0xdeadbeef, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_NO_LDT);
    ok(ReturnLength == 0xdeadbeef, "return length %#lx\n", ReturnLength);
    Status = QueryDescriptor(Context.SegDs + 0x100, sizeof(Entry), &Entry, &ReturnLength);
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);
    ok(ReturnLength == 0xdeadbeef, "return length %#lx\n", ReturnLength);
#endif
}

static DWORD WINAPI StartRoutineA(PVOID Parameter) { return 1; }
static DWORD WINAPI StartRoutineB(PVOID Parameter) { return 2; }

static
void
Test_ThreadWin32StartAddressFromContext(void)
{
    SIZE_T StackSize = 0x10000;
    INITIAL_TEB InitialTeb = { 0 };
    CLIENT_ID ClientId;
    CONTEXT Context;
    HANDLE Thread = NULL;
    PVOID Start = (PVOID)0x1234, ThreadStart;
    PUCHAR Stack;
    ULONG Length = 0;
    NTSTATUS Status;

    ThreadStart = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlUserThreadStart");
    Stack = VirtualAlloc(NULL, StackSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!ThreadStart || !Stack)
    {
        skip("No RtlUserThreadStart or stack\n");
        return;
    }

    memset(&Context, 0, sizeof(Context));
    Context.ContextFlags = CONTEXT_FULL;
    ok(GetThreadContext(GetCurrentThread(), &Context), "GetThreadContext failed: %lu\n", GetLastError());
    Context.ContextFlags = CONTEXT_FULL;
    /* The thread starts at RtlUserThreadStart with the routine and its parameter in the registers it takes them in */
#if defined(_M_IX86)
    Context.Eip = (ULONG_PTR)ThreadStart;
    Context.Esp = (ULONG_PTR)(Stack + StackSize - 0x20);
    Context.Eax = (ULONG_PTR)StartRoutineA;
    Context.Ebx = (ULONG_PTR)StartRoutineB;
#elif defined(_M_AMD64)
    Context.Rip = (ULONG_PTR)ThreadStart;
    Context.Rsp = (ULONG_PTR)(Stack + StackSize - 0x48);
    Context.Rcx = (ULONG_PTR)StartRoutineA;
    Context.Rdx = (ULONG_PTR)StartRoutineB;
#elif defined(_M_ARM64)
    Context.Pc = (ULONG_PTR)ThreadStart;
    Context.Sp = (ULONG_PTR)(Stack + StackSize - 0x40);
    Context.X0 = (ULONG_PTR)StartRoutineA;
    Context.X1 = (ULONG_PTR)StartRoutineB;
#else
    skip("No thread start registers for this architecture\n");
    VirtualFree(Stack, 0, MEM_RELEASE);
    return;
#endif
    InitialTeb.StackBase = Stack + StackSize;
    InitialTeb.StackLimit = Stack;
    InitialTeb.AllocatedStackBase = Stack;

    Status = NtCreateThread(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), &ClientId, &Context, &InitialTeb, TRUE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        VirtualFree(Stack, 0, MEM_RELEASE);
        return;
    }

    Status = NtQueryInformationThread(Thread, ThreadQuerySetWin32StartAddress, &Start, sizeof(Start), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Length, sizeof(PVOID));
    ok(Start == (PVOID)StartRoutineA, "start address %p, routine %p, parameter %p\n", Start, StartRoutineA, StartRoutineB);

    ok_ntstatus(NtTerminateThread(Thread, 0), STATUS_SUCCESS);
    ok_long(WaitForSingleObject(Thread, 5000), WAIT_OBJECT_0);
    NtClose(Thread);
    VirtualFree(Stack, 0, MEM_RELEASE);
}

START_TEST(NtQueryInformationThread)
{
    Test_ThreadBasicInformationClass();
    Test_ThreadHideFromDebuggerClass();
    Test_ThreadQueryAlignmentProbe();
    Test_ThreadNameInformation();
    Test_ThreadCycleTimeShortRun();
    Test_ThreadCycleTimeRunning();
    Test_ThreadDescriptorTableEntry();
    Test_ThreadWin32StartAddressFromContext();
}
