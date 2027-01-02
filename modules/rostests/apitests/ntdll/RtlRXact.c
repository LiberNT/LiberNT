/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the registry transactions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

#define TEST_KEY L"SOFTWARE\\LiberNTRXactTest"
#define DELETE_KEY 1
#define SET_VALUE 2

typedef struct _CONTEXT_HEADER
{
    HANDLE RootDirectory;
    HANDLE KeyHandle;
    BOOLEAN HandlesValid;
    PULONG Log;
} CONTEXT_HEADER, *PCONTEXT_HEADER;

typedef NTSTATUS (NTAPI *PFN_INITIALIZE)(HANDLE, BOOLEAN, PCONTEXT_HEADER *);
typedef NTSTATUS (NTAPI *PFN_CONTEXT)(PCONTEXT_HEADER);
typedef NTSTATUS (NTAPI *PFN_ADD_ATTRIBUTE)(PCONTEXT_HEADER, ULONG, PUNICODE_STRING, HANDLE, PUNICODE_STRING, ULONG, PVOID, ULONG);
typedef NTSTATUS (NTAPI *PFN_ADD)(PCONTEXT_HEADER, ULONG, PUNICODE_STRING, ULONG, PVOID, ULONG);

static PFN_INITIALIZE pInitialize;
static PFN_CONTEXT pStart, pAbort, pApply, pApplyNoFlush;
static PFN_ADD_ATTRIBUTE pAddAttribute;
static PFN_ADD pAdd;
static HKEY TestRoot;
static UNICODE_STRING Sub = RTL_CONSTANT_STRING(L"sub");
static UNICODE_STRING Deep = RTL_CONSTANT_STRING(L"x\\y");
static UNICODE_STRING Value = RTL_CONSTANT_STRING(L"value");
static UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");

static
BOOLEAN
HasValue(
    _In_ PCWSTR Key,
    _In_opt_ PCWSTR Name,
    _In_ ULONG Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    BYTE Buffer[200];
    DWORD FoundType, FoundSize = sizeof(Buffer);
    HKEY Handle;
    LONG Error;

    if (RegOpenKeyExW(TestRoot, Key, 0, KEY_READ, &Handle))
        return FALSE;
    Error = RegQueryValueExW(Handle, Name, NULL, &FoundType, Buffer, &FoundSize);
    RegCloseKey(Handle);
    return Error == ERROR_SUCCESS && FoundType == Type && FoundSize == Size && !memcmp(Buffer, Data, Size);
}

static
BOOLEAN
HasKey(
    _In_ PCWSTR Key)
{
    HKEY Handle;

    if (RegOpenKeyExW(TestRoot, Key, 0, KEY_READ, &Handle))
        return FALSE;
    RegCloseKey(Handle);
    return TRUE;
}

static
VOID
Reset(VOID)
{
    if (TestRoot)
        RegCloseKey(TestRoot);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, TEST_KEY);
    ok(!RegCreateKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &TestRoot, NULL), "No test key\n");
}

static
VOID
TestActions(VOID)
{
    static const ULONG Info[3] = { 1, 0, 0 };
    static BYTE Large[70000];
    PCONTEXT_HEADER Context = NULL;
    HKEY Key;
    ULONG Index;
    NTSTATUS Status;

    Reset();
    ok_ntstatus(pInitialize(TestRoot, TRUE, &Context), STATUS_RXACT_STATE_CREATED);
    if (!Context)
        return;
    ok(HasValue(L"RXACT", NULL, REG_NONE, Info, sizeof(Info)), "Wrong revision value\n");
    ok(Context->RootDirectory == TestRoot && Context->KeyHandle != NULL && Context->HandlesValid == TRUE && Context->Log == NULL,
       "Wrong context\n");

    ok_ntstatus(pAbort(Context), STATUS_RXACT_INVALID_STATE);
    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok(Context->Log && Context->Log[0] == 0 && Context->Log[1] == 0x4000 && Context->Log[2] == 16, "Wrong new log\n");
    ok_ntstatus(pStart(Context), STATUS_RXACT_INVALID_STATE);
    for (Index = 0; Index < 7; Index++)
    {
        Status = pAdd(Context, Index, &Sub, REG_BINARY, "abcdefg", 7);
        ok(Status == (Index == DELETE_KEY || Index == SET_VALUE ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER),
           "Operation %lu: %lx\n", Index, Status);
        Status = pAddAttribute(Context, Index, &Sub, INVALID_HANDLE_VALUE, &Value, REG_DWORD, "wxyz", 4);
        ok(Status == (Index == DELETE_KEY || Index == SET_VALUE ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER),
           "Operation %lu with attribute: %lx\n", Index, Status);
    }
    ok(Context->Log[0] == 4, "%lu operations\n", Context->Log[0]);
    ok_ntstatus(pAbort(Context), STATUS_SUCCESS);
    ok(!HasKey(L"sub"), "An aborted action was run\n");

    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, 5, "abcdefg", 7), STATUS_SUCCESS);
    ok_ntstatus(pAddAttribute(Context, SET_VALUE, &Sub, INVALID_HANDLE_VALUE, &Value, REG_DWORD, "wxyz", 4), STATUS_SUCCESS);
    ok(!HasKey(L"sub"), "The action ran early\n");
    ok_ntstatus(pApply(Context), STATUS_SUCCESS);
    ok(Context->Log == NULL, "The log is still there\n");
    ok(HasValue(L"sub", NULL, 5, "abcdefg", 7) && HasValue(L"sub", L"value", REG_DWORD, "wxyz", 4), "Wrong values\n");
    ok(!HasValue(L"RXACT", L"Log", REG_NONE, "", 0), "The log is still in the registry\n");

    ok(!RegOpenKeyExW(TestRoot, L"sub", 0, KEY_ALL_ACCESS, &Key), "No key\n");
    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAddAttribute(Context, SET_VALUE, &Deep, Key, &Empty, REG_DWORD, "1234", 4), STATUS_SUCCESS);
    ok_ntstatus(pApplyNoFlush(Context), STATUS_SUCCESS);
    ok(HasValue(L"sub", NULL, REG_DWORD, "1234", 4), "The handle was not used\n");
    RegCloseKey(Key);

    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAddAttribute(Context, DELETE_KEY, &Sub, INVALID_HANDLE_VALUE, &Value, 0, NULL, 0), STATUS_SUCCESS);
    ok_ntstatus(pApply(Context), STATUS_SUCCESS);
    ok(!HasKey(L"sub"), "The key was not deleted\n");
    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, DELETE_KEY, &Sub, 0, NULL, 0), STATUS_SUCCESS);
    ok_ntstatus(pApply(Context), STATUS_SUCCESS);

    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, REG_DWORD, "good", 4), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Deep, REG_DWORD, "deep", 4), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, REG_DWORD, "last", 4), STATUS_SUCCESS);
    ok_ntstatus(pApply(Context), STATUS_OBJECT_NAME_NOT_FOUND);
    ok(HasValue(L"sub", NULL, REG_DWORD, "good", 4), "The actions before the failure are not kept\n");
    ok(!HasValue(L"RXACT", L"Log", REG_NONE, "", 0), "The log is still in the registry\n");
    ok_ntstatus(pAbort(Context), STATUS_SUCCESS);

    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    for (Index = 0; Index < 6; Index++)
    {
        ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, REG_BINARY, Large, 5000), STATUS_SUCCESS);
        ok(Context->Log[1] == (Index < 3 ? 0x4000 : 0x8000) && Context->Log[2] <= Context->Log[1], "%lu: log size %lx of %lx\n",
           Index, Context->Log[2], Context->Log[1]);
    }
    ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, REG_BINARY, Large, sizeof(Large)), STATUS_SUCCESS);
    ok_hex(Context->Log[1], 0x20000);
    ok_ntstatus(pAbort(Context), STATUS_SUCCESS);
}

static
VOID
TestRecovery(VOID)
{
    static const struct
    {
        ULONG Type;
        ULONG Size;
        ULONG Revision;
        NTSTATUS Status;
    } Revisions[] =
    {
        { REG_NONE, 12, 1, STATUS_SUCCESS }, { REG_BINARY, 12, 1, STATUS_SUCCESS }, { REG_NONE, 12, 2, STATUS_UNKNOWN_REVISION },
        { REG_NONE, 4, 1, STATUS_UNKNOWN_REVISION }, { REG_NONE, 16, 1, STATUS_BUFFER_OVERFLOW },
    };
    PCONTEXT_HEADER Context = NULL, Second;
    ULONG Info[4] = { 0 };
    BYTE Log[200];
    ULONG Size, Index;
    NTSTATUS Status;
    HKEY Key;

    Reset();
    ok_ntstatus(pInitialize(TestRoot, FALSE, &Context), STATUS_RXACT_STATE_CREATED);
    if (!Context)
        return;
    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Sub, 5, "abcdefg", 7), STATUS_SUCCESS);
    Size = Context->Log[2];
    ok(Size <= sizeof(Log), "%lu bytes\n", Size);
    Size = min(Size, sizeof(Log));
    memcpy(Log, Context->Log, Size);
    ok(!RegOpenKeyExW(TestRoot, L"RXACT", 0, KEY_ALL_ACCESS, &Key), "No key\n");

    for (Index = 0; Index < 3; Index++)
    {
        RegDeleteTreeW(TestRoot, L"sub");
        RegSetValueExW(Key, L"Log", 0, Index == 1 ? REG_BINARY : REG_NONE, Log, Size - (Index == 2));
        Second = NULL;
        ok_ntstatus(pInitialize(TestRoot, FALSE, &Second), STATUS_RXACT_COMMIT_NECESSARY);
        ok(Second && Second->HandlesValid, "%lu: context %p\n", Index, Second);
        ok(!HasKey(L"sub"), "%lu: the log was run\n", Index);
        Second = NULL;
        ok_ntstatus(pInitialize(TestRoot, TRUE, &Second), STATUS_SUCCESS);
        ok(Second && Second->HandlesValid && !Second->Log, "%lu: context %p\n", Index, Second);
        ok(HasValue(L"sub", NULL, 5, "abcdefg", 7), "%lu: the log was not run\n", Index);
        ok(RegQueryValueExW(Key, L"Log", NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND, "%lu: the log is still there\n", Index);
    }

    ok_ntstatus(pAbort(Context), STATUS_SUCCESS);
    ok_ntstatus(pStart(Context), STATUS_SUCCESS);
    ok_ntstatus(pAdd(Context, SET_VALUE, &Deep, REG_DWORD, "deep", 4), STATUS_SUCCESS);
    RegSetValueExW(Key, L"Log", 0, REG_NONE, (PBYTE)Context->Log, Context->Log[2]);
    Second = NULL;
    ok_ntstatus(pInitialize(TestRoot, TRUE, &Second), STATUS_OBJECT_NAME_NOT_FOUND);
    ok(Second && !Second->HandlesValid && Second->Log, "Context %p\n", Second);
    ok(RegQueryValueExW(Key, L"Log", NULL, NULL, NULL, NULL) == ERROR_SUCCESS, "The log is gone\n");
    RegDeleteValueW(Key, L"Log");
    ok_ntstatus(pAbort(Context), STATUS_SUCCESS);

    for (Index = 0; Index < RTL_NUMBER_OF(Revisions); Index++)
    {
        Info[0] = Revisions[Index].Revision;
        RegSetValueExW(Key, NULL, 0, Revisions[Index].Type, (PBYTE)Info, Revisions[Index].Size);
        Second = NULL;
        Status = pInitialize(TestRoot, TRUE, &Second);
        ok(Status == Revisions[Index].Status, "Revision %lu: %lx\n", Index, Status);
        ok(Second && Second->HandlesValid && Second->KeyHandle, "Revision %lu: context %p\n", Index, Second);
    }
    RegCloseKey(Key);

    Second = NULL;
    ok_ntstatus(pInitialize(NULL, TRUE, &Second), STATUS_OBJECT_PATH_SYNTAX_BAD);
    ok(Second == NULL, "Context %p\n", Second);
}

START_TEST(RtlRXact)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pInitialize = (PFN_INITIALIZE)GetProcAddress(Ntdll, "RtlInitializeRXact");
    pStart = (PFN_CONTEXT)GetProcAddress(Ntdll, "RtlStartRXact");
    pAbort = (PFN_CONTEXT)GetProcAddress(Ntdll, "RtlAbortRXact");
    pApply = (PFN_CONTEXT)GetProcAddress(Ntdll, "RtlApplyRXact");
    pApplyNoFlush = (PFN_CONTEXT)GetProcAddress(Ntdll, "RtlApplyRXactNoFlush");
    pAddAttribute = (PFN_ADD_ATTRIBUTE)GetProcAddress(Ntdll, "RtlAddAttributeActionToRXact");
    pAdd = (PFN_ADD)GetProcAddress(Ntdll, "RtlAddActionToRXact");
    ok(pInitialize && pStart && pAbort && pApply && pApplyNoFlush && pAddAttribute && pAdd, "A function is missing\n");
    if (!pInitialize || !pStart || !pAbort || !pApply || !pApplyNoFlush || !pAddAttribute || !pAdd)
        return;

    TestActions();
    TestRecovery();
    RegCloseKey(TestRoot);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, TEST_KEY);
}
