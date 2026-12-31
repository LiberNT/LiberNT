/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The service asks to be told of a stop and of nothing else: a sleep leaves its connections alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
static void Release(void *Block);
#define main ServiceMainFunction
#define free(Block) Release(Block)
#include "base/services/smbc/service.c"
#undef main
#undef free
#include "mrxsmb_write.h"
#include <hostcheck.h>

static SERVICE_STATUS Told;
static int Stops, Helpers;

BOOL WINAPI SetServiceStatus(SERVICE_STATUS_HANDLE Handle, LPSERVICE_STATUS Status)
{
    HOST_CHECK(Handle == g_StatusHandle);
    Told = *Status;
    return TRUE;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    HOST_CHECK(Event == g_StopEvent);
    Stops++;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context,
                           DWORD Flags, LPDWORD Id)
{
    HOST_CHECK(Start == SmbcStopHelper && Context == NULL);
    Helpers++;
    return (HANDLE)3;
}

BOOL WINAPI CloseHandle(HANDLE Object)
{
    HOST_CHECK(Object == (HANDLE)3);
    return TRUE;
}

static BOOLEAN Leaked;

static void Release(void *Block)
{
    if (Block != NULL && memmem(Block, malloc_usable_size(Block), L"S3cret", 12) != NULL)
        Leaked = TRUE;
    free(Block);
}

static UCHAR LoopRecord[SMB2_RDR_MAX_RECORD + 0x20000];
static ULONG LoopLength, Reads, Completions, Answered, LastError;
static NTSTATUS LastStatus;
static BOOLEAN HandlesIt, Queued;
static PSMBC_WORK_ITEM LastWork;
static BOOLEAN NobodyWaits;
static ULONG Unlocked, Closed;
static ULONGLONG LastXid, CalledOff;

NTSTATUS SmbcEngineWritePath(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params, PUCHAR Buffer, ULONG Capacity,
                             PULONG DataLength, PULONG Information, PCHAR Text, ULONG TextSize)
{
    return SMBC_STATUS_SUCCESS;
}

VOID SmbcEngineTooLate(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params)
{
    HOST_CHECK((PUCHAR)Params == (PUCHAR)Upcall + Upcall->Params.Offset);
    Unlocked += Upcall->Opcode == SMB2_OP_LOCK;
}

NTSTATUS SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                          PULONG Length)
{
    *Length = sizeof(SMB2_CREATE_RESULT);
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS SmbcEngineCloseHandle(ULONGLONG Handle) { Closed++; return SMBC_STATUS_SUCCESS; }

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name) { return (HANDLE)3; }
DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout) { return WAIT_TIMEOUT; }
DWORD WINAPI GetLastError(VOID) { return LastError; }

BOOL WINAPI DeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InLength, LPVOID Out, DWORD OutLength, LPDWORD Returned,
                            LPOVERLAPPED Overlapped)
{
    if (Code == IOCTL_SMB2_READ)
    {
        Reads++;
        HOST_CHECK(Reads < 10);
        if (LoopLength == 0 || Reads >= 10)
        {
            LastError = ERROR_NOT_READY;
            return FALSE;
        }
        if (OutLength < LoopLength)
        {
            LastError = ERROR_INSUFFICIENT_BUFFER;
            return FALSE;
        }
        memcpy(Out, LoopRecord, LoopLength);
        *Returned = LoopLength;
        LoopLength = 0;
        return TRUE;
    }
    if (Code == IOCTL_SMB2_WRITE)
    {
        PSMB2_COMPLETION Completion = In;

        HOST_CHECK(InLength == Completion->Size && Completion->Data.Offset + Completion->Data.Length <= InLength);
        Completions++;
        Answered = Completion->Data.Length;
        LastStatus = Completion->Status;
        LastXid = Completion->Xid;
        LastError = ERROR_NOT_FOUND;
        return !NobodyWaits;
    }
    return TRUE;
}

BOOL SmbcMappingsIsSlow(const UCHAR *Data, ULONG Length) { return Length >= 10 && !memcmp(Data, L"LOGON", 10); }

BOOL SmbcMappingsControl(PSMB2_UPCALL_HEADER Upcall, PUCHAR Data)
{
    if (!HandlesIt)
        return FALSE;
    memcpy(Data, L"OK|0", 8);
    return SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_SUCCESS, 8, Data, 8);
}

VOID SmbcEngineRingAdd(PSMB2_UPCALL_HEADER Upcall, NTSTATUS Status, ULONG Information, PCSTR Text) { }
VOID SmbcLog(PCSTR Format, ...) { }
VOID SmbcCallBegin(PSMBC_CALL Call, ULONGLONG Xid) { }
VOID SmbcCallEnd(PSMBC_CALL Call) { }
BOOL WINAPI TlsSetValue(DWORD Slot, LPVOID Value) { return TRUE; }

VOID SmbcCallCancel(ULONGLONG Xid)
{
    HOST_CHECK_MSG(Completions == 0, "the driver heard of the cancel before the server");
    CalledOff = Xid;
}

BOOL SmbcWorkersRun(PSMBC_WORK_ITEM Item) { LastWork = Item; return Queued; }

static PSMB2_UPCALL_HEADER Echo(PCWSTR Text, ULONG Total)
{
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)LoopRecord;

    memset(LoopRecord, 0, sizeof(LoopRecord));
    Header->Size = LoopLength = Total;
    Header->Version = SMB2_RDR_PROTOCOL_VERSION;
    Header->Opcode = SMB2_OP_ECHO;
    Header->Xid = 7;
    Header->Params.Offset = sizeof(*Header);
    Header->Params.Length = sizeof(SMB2_UPCALL_PARAMS);
    Header->Data.Length = (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR);
    Header->Data.Offset = Total - Header->Data.Length;
    Header->DataCapacity = 2048;
    memcpy(LoopRecord + Header->Data.Offset, Text, Header->Data.Length);
    return Header;
}

/* One user's request, however long its names are, is no reason to leave everybody's */
static void TestLongRecord(void)
{
    ULONG Total;

    for (Total = SMB2_RDR_MAX_RECORD - 8; Total <= sizeof(LoopRecord); Total += 8 + (Total > SMB2_RDR_MAX_RECORD ? 0x1000 : 0))
    {
        Echo(L"hello", Total);
        Reads = Completions = 0;
        HOST_CHECK(EngineLoop() == NO_ERROR);
        HOST_CHECK_MSG(Completions == 1 && Answered == 12, "a record of %u bytes: %u reads, %u answers", (unsigned)Total,
                       (unsigned)Reads, (unsigned)Completions);
    }
}

/* Every command is answered once, one that makes no sense as well, and leaves no password behind */
static void TestCommands(void)
{
    static const WCHAR Text[] = L"LOGON|nas|3|9|joeS3cretPw!";
    ULONG Size;

    for (HandlesIt = 0; HandlesIt < 2; HandlesIt++)
    {
        Size = Echo(Text, 2048)->Size;
        Completions = 0;
        Leaked = FALSE;
        SmbcHandleUpcall(LoopRecord, Size);
        HOST_CHECK_MSG(Completions == 1, "handled %d: %u answers", HandlesIt, (unsigned)Completions);
        HOST_CHECK(memmem(LoopRecord, sizeof(LoopRecord), L"S3cret", 12) == NULL);
        HOST_CHECK_MSG(!Leaked, "handled %d: the password is in freed memory", HandlesIt);
    }
    Echo(Text, 2048);
    Reads = Completions = 0;
    Queued = FALSE;
    HOST_CHECK(EngineLoop() == NO_ERROR);
    HOST_CHECK(Completions == 1 && LastStatus == (NTSTATUS)SMBC_STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(!Leaked, "a command without a worker: the password is in freed memory");
}

/* What the server gave to a request that nobody waits for any more goes back: the program was told that it has nothing */
static void TestTooLate(void)
{
    static const USHORT Opcodes[] = { SMB2_OP_LOCK, SMB2_OP_CREATE, SMB2_OP_FLUSH };
    ULONG Size, i, Gone;

    for (i = 0; i < RTL_NUMBER_OF(Opcodes); i++)
        for (Gone = 0; Gone < 2; Gone++)
        {
            PSMB2_UPCALL_HEADER Header = Echo(L"", 2048);

            Size = Header->Size;
            Header->Opcode = Opcodes[i];
            NobodyWaits = Gone;
            Unlocked = Closed = 0;
            SmbcHandleUpcall(LoopRecord, Size);
            NobodyWaits = FALSE;
            HOST_CHECK_MSG(Unlocked == (Gone && Opcodes[i] == SMB2_OP_LOCK), "opcode %u, gone %u: %u unlocks", Opcodes[i], Gone, Unlocked);
            HOST_CHECK_MSG(Closed == (Gone && Opcodes[i] == SMB2_OP_CREATE), "opcode %u, gone %u: %u closes", Opcodes[i], Gone, Closed);
        }
}

/* The driver ends a cancelled lock when the server has been told, or when nobody can tell it */
static void TestCancel(void)
{
    PSMB2_UPCALL_HEADER Header;

    for (Queued = 0; Queued < 2; Queued++)
    {
        Header = Echo(L"", 2048);
        Header->Opcode = SMB2_OP_CANCEL;
        ((PSMB2_UPCALL_PARAMS)(LoopRecord + Header->Params.Offset))->Cancel.Xid = 5;
        Reads = Completions = 0;
        CalledOff = LastXid = 0;
        HOST_CHECK(EngineLoop() == NO_ERROR);
        if (Queued)
        {
            HOST_CHECK(Completions == 0);
            LastWork->Routine(LastWork);
        }
        HOST_CHECK_MSG(CalledOff == (Queued ? 5 : 0), "call %u", (unsigned)CalledOff);
        HOST_CHECK_MSG(Completions == 1 && LastXid == 5 && LastStatus == (NTSTATUS)SMBC_STATUS_CANCELLED,
                       "queued %u: %u answers, the last to %u with 0x%08X", Queued, (unsigned)Completions, (unsigned)LastXid,
                       (unsigned)LastStatus);
    }
    Queued = FALSE;
}

int main(void)
{
    static const DWORD Others[] = { SERVICE_START_PENDING, SERVICE_STOP_PENDING, SERVICE_STOPPED };
    size_t Index;

    g_StatusHandle = (SERVICE_STATUS_HANDLE)1;
    g_StopEvent = (HANDLE)2;

    HOST_CHECK(ReportStatus(SERVICE_RUNNING, NO_ERROR, 0));
    HOST_CHECK(Told.dwCurrentState == SERVICE_RUNNING);
    HOST_CHECK_MSG(Told.dwControlsAccepted == SERVICE_ACCEPT_STOP, "accepts %#lx", (unsigned long)Told.dwControlsAccepted);
    for (Index = 0; Index < RTL_NUMBER_OF(Others); Index++)
    {
        HOST_CHECK(ReportStatus(Others[Index], NO_ERROR, 0));
        HOST_CHECK(Told.dwCurrentState == Others[Index] && Told.dwControlsAccepted == 0);
    }

    HOST_CHECK(ServiceCtrlHandler(SERVICE_CONTROL_INTERROGATE, 0, NULL, NULL) == NO_ERROR);
    HOST_CHECK(Stops == 0 && Helpers == 0);
    HOST_CHECK(ServiceCtrlHandler(SERVICE_CONTROL_STOP, 0, NULL, NULL) == NO_ERROR);
    HOST_CHECK(Stops == 1 && Helpers == 1);
    TestLongRecord();
    TestCommands();
    TestTooLate();
    TestCancel();
    return HOST_CHECK_DONE();
}
