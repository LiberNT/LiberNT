/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Minimal custom verifier provider used by the ntdll apitest
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <windows.h>
#include <winternl.h>
#include <libernt/verifier.h>

#ifndef AVRF_TEST_ID
#define AVRF_TEST_ID 49
#endif
#ifndef AVRF_TEST_FAIL_VERIFIER
#define AVRF_TEST_FAIL_VERIFIER 0
#endif
#ifndef AVRF_TEST_FAIL_ATTACH
#define AVRF_TEST_FAIL_ATTACH 0
#endif

NTSTATUS
NTAPI
NtWriteFile(
    _In_ HANDLE FileHandle,
    _In_opt_ HANDLE Event,
    _In_opt_ PIO_APC_ROUTINE ApcRoutine,
    _In_opt_ PVOID ApcContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ PLARGE_INTEGER ByteOffset,
    _In_opt_ PULONG Key);

static VOID
AvrfpTestEvent(CHAR Event)
{
    static WCHAR LogPathBuffer[] = L"\\??\\C:\\avrf-provider-test.log";
    CHAR Text[3];
    UNICODE_STRING LogPath;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE FileHandle;
    NTSTATUS Status;

    Text[0] = (CHAR)AVRF_TEST_ID;
    Text[1] = Event;
    Text[2] = '\n';

    LogPath.Length = sizeof(LogPathBuffer) - sizeof(WCHAR);
    LogPath.MaximumLength = sizeof(LogPathBuffer);
    LogPath.Buffer = LogPathBuffer;
    InitializeObjectAttributes(&Attributes,
                               &LogPath,
                               OBJ_CASE_INSENSITIVE,
                               NULL,
                               NULL);

    Status = NtCreateFile(&FileHandle,
                          FILE_APPEND_DATA | SYNCHRONIZE,
                          &Attributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN_IF,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
        return;

    NtWriteFile(FileHandle, NULL, NULL, NULL, &IoStatus, Text, sizeof(Text), NULL, NULL);
    NtClose(FileHandle);
}

static RTL_VERIFIER_DLL_DESCRIPTOR AvrfpTestDlls[] =
{
    { NULL, 0, NULL, NULL }
};

static RTL_VERIFIER_PROVIDER_DESCRIPTOR AvrfpTestDescriptor =
{
    sizeof(AvrfpTestDescriptor),
    AvrfpTestDlls,
    NULL,
    NULL,
    NULL,
    0,
    0,
    NULL,
    NULL,
    NULL,
    NULL
};

BOOL
WINAPI
DllMain(HMODULE Instance, DWORD Reason, LPVOID Reserved)
{
    (void)Instance;

    if (Reason == DLL_PROCESS_VERIFIER)
    {
        AvrfpTestEvent('V');
#if AVRF_TEST_FAIL_VERIFIER
        (void)AvrfpTestDescriptor;
        return FALSE;
#else
        AvrfpTestDescriptor.Length = sizeof(AvrfpTestDescriptor);
        *(PRTL_VERIFIER_PROVIDER_DESCRIPTOR *)Reserved = &AvrfpTestDescriptor;
        return TRUE;
#endif
    }

    if (Reason == DLL_PROCESS_ATTACH)
    {
        AvrfpTestEvent('A');
#if AVRF_TEST_FAIL_ATTACH
        return FALSE;
#endif
    }
    else if (Reason == DLL_PROCESS_DETACH)
    {
        AvrfpTestEvent('D');
    }
    else if (Reason == DLL_THREAD_ATTACH)
    {
        AvrfpTestEvent('T');
    }
    else if (Reason == DLL_THREAD_DETACH)
    {
        AvrfpTestEvent('t');
    }

    return TRUE;
}
