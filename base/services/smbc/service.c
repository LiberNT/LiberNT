/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     smbc service: starts the redirector and answers its upcalls
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * A Win32 service on the nfsd pattern (base/services/nfsd/service.c): ServiceMain
 * opens the redirector's control device, sends START with the protocol version,
 * starts the engine, then loops on IOCTL_SMB2_READ. ECHO is answered in the
 * loop itself (the payload back, or the ring of the last upcalls for a "status"
 * payload, which is what `smbc --status` asks for); every other upcall is handed to
 * a worker thread that runs the operation (engine.c) and completes it through
 * IOCTL_SMB2_WRITE. The control handler must not block and does not call SetServiceStatus (that
 * takes the SCM's service database exclusively, rpcserver.c:1955, while the SCM waits for the
 * handler to return). On a synchronous device handle the I/O manager serializes the requests of
 * one file object, so the STOP IOCTL sent from the handler waited behind the reader's pending
 * READ, and the service did not stop in time. The device is therefore
 * opened FILE_FLAG_OVERLAPPED, every request waits on its own OVERLAPPED, and the handler only
 * sets the stop event and starts a helper thread that sends the STOP IOCTL on a handle of its
 * own.
 */
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include "smbc.h"
#include "mappings.h"
#include "servers.h"
#include "workers.h"

#define SMBC_SERVICE_NAME "smbc"
#define SMBC_DISPLAY_NAME "LiberNT SMB Client Engine"

/* what `smbc --status` sends as an ECHO payload */
#define SMBC_STATUS_PAYLOAD   "status"
#define SMBC_STATUS_PAYLOAD_BYTES (sizeof(SMBC_STATUS_PAYLOAD) - 1)

static SERVICE_STATUS_HANDLE g_StatusHandle;
static SERVICE_STATUS g_Status;
static HANDLE g_StopEvent;
static HANDLE g_Device = INVALID_HANDLE_VALUE;
static LONG g_Workers;              /* the workers and the connections' reader threads still running */

/* one upcall handed to a worker thread: the record, the completion buffers */
typedef struct _SMBC_WORK {
    SMBC_WORK_ITEM Item;
    SMBC_CALL Call;
    PUCHAR Upcall;
    PUCHAR Completion;
} SMBC_WORK, *PSMBC_WORK;

/* the upcall a worker is handling, for the log */
static LONG volatile g_CurrentOpcode = -1;
static LONG volatile g_CurrentXid = -1;

static DWORD g_CallSlot = TLS_OUT_OF_INDEXES;

PSMBC_CALL
SmbcCallCurrent(VOID)
{
    return g_CallSlot != TLS_OUT_OF_INDEXES ? TlsGetValue(g_CallSlot) : NULL;
}

BOOL
SmbcCallOver(VOID)
{
    PSMBC_CALL Call = SmbcCallCurrent();

    return Call != NULL && ReadAcquire((const LONG volatile *)&Call->Cancelled);
}

VOID
SmbcWorkerEnter(VOID)
{
    InterlockedIncrement(&g_Workers);
}

VOID
SmbcWorkerLeave(VOID)
{
    InterlockedDecrement(&g_Workers);
}

static BOOL
ReportStatus(DWORD State, DWORD Win32ExitCode, DWORD WaitHint)
{
    static DWORD CheckPoint = 1;

    /* never called from the control handler: see the file comment */
    g_Status.dwCurrentState = State;
    g_Status.dwWin32ExitCode = Win32ExitCode;
    g_Status.dwWaitHint = WaitHint;
    g_Status.dwControlsAccepted = (State == SERVICE_RUNNING) ? SERVICE_ACCEPT_STOP : 0;
    if (State == SERVICE_RUNNING || State == SERVICE_STOPPED)
        g_Status.dwCheckPoint = 0;
    else
        g_Status.dwCheckPoint = CheckPoint++;
    return SetServiceStatus(g_StatusHandle, &g_Status);
}

/* the device is opened FILE_FLAG_OVERLAPPED: on a synchronous handle the I/O manager holds the
 * file object's lock for the duration of each request, so a READ pending in the driver blocked
 * every WRITE and STOP on the same handle until it returned;
 * every request here carries its own OVERLAPPED and waits on it instead */
static BOOL
SmbcIoControl(DWORD Code, const VOID *Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
              PULONG Returned)
{
    OVERLAPPED Overlapped;
    HANDLE Event;
    BOOL Ok;

    RtlZeroMemory(&Overlapped, sizeof(Overlapped));
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Event == NULL)
        return FALSE;
    Overlapped.hEvent = Event;
    Ok = DeviceIoControl(g_Device, Code, (PVOID)Input, InputLength, Output, OutputLength, Returned, &Overlapped);
    if (!Ok && GetLastError() == ERROR_IO_PENDING)
        Ok = GetOverlappedResult(g_Device, &Overlapped, Returned, TRUE);
    CloseHandle(Event);
    return Ok;
}

static VOID
SmbcStopRedirector(VOID)
{
    DWORD Returned = 0;

    if (g_Device != INVALID_HANDLE_VALUE)
        SmbcIoControl(IOCTL_SMB2_STOP, NULL, 0, NULL, 0, &Returned);
}

/* the STOP IOCTL on a handle of its own, from a thread of its own (see ServiceCtrlHandler) */
static DWORD WINAPI
SmbcStopHelper(PVOID Context)
{
    HANDLE Device;
    DWORD Returned = 0, Tick = GetTickCount(), Error;

    UNREFERENCED_PARAMETER(Context);
    Device = CreateFile(SMB2_RDR_USER_DEVICE_NAME_A, GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        SmbcLog("smbc: stop helper: cannot open the device, error %lu\n", GetLastError());
    else
    {
        if (!DeviceIoControl(Device, IOCTL_SMB2_STOP, NULL, 0, NULL, 0, &Returned, NULL))
        {
            Error = GetLastError();
            /* the redirector's library has no stop (RxStopMinirdr is a stub): STATUS_NOT_IMPLEMENTED comes
             * back as ERROR_INVALID_FUNCTION; the redirector stays loaded and the next start reuses it */
            if (Error == ERROR_INVALID_FUNCTION)
                SmbcLog("smbc: stop helper: the redirector does not implement the stop: left loaded\n");
            else
                SmbcLog("smbc: stop helper: STOP returned error %lu\n", Error);
        }
        else
            SmbcLog("smbc: stop helper: STOP sent\n");
        CloseHandle(Device);
    }
    SmbcLog("smbc: stop helper: done in %lu ms\n", GetTickCount() - Tick);
    return 0;
}

static BOOL
SmbcWriteCompletion(ULONGLONG Xid, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength)
{
    PSMB2_COMPLETION Completion;
    PUCHAR Buffer;
    DWORD Written = 0;
    BOOL Ok;

    Buffer = malloc(sizeof(SMB2_COMPLETION) + DataLength);
    if (Buffer == NULL)
        return FALSE;
    Completion = (PSMB2_COMPLETION)Buffer;
    RtlZeroMemory(Completion, sizeof(SMB2_COMPLETION));
    Completion->Size = sizeof(SMB2_COMPLETION) + DataLength;
    Completion->Version = SMB2_RDR_PROTOCOL_VERSION;
    Completion->Xid = Xid;
    Completion->Status = Status;
    Completion->Information = Information;
    Completion->Data.Offset = sizeof(SMB2_COMPLETION);
    Completion->Data.Length = DataLength;
    if (DataLength != 0)
        memcpy(Completion + 1, Data, DataLength);
    Ok = SmbcIoControl(IOCTL_SMB2_WRITE, Buffer, Completion->Size, NULL, 0, &Written);
    if (!Ok)
        SmbcLog("smbc: WRITE xid %I64u failed with %lu\n", Xid, GetLastError());
    free(Buffer);
    return Ok;
}

VOID
SmbcCallSent(ULONGLONG Xid)
{
    SmbcWriteCompletion(Xid, SMBC_STATUS_PENDING, 0, NULL, 0);
}

/* the operation behind one upcall: the data section is filled, the completion goes out */
static VOID
SmbcHandleUpcall(PUCHAR Record, ULONG RecordSize)
{
    PSMB2_UPCALL_HEADER Upcall = (PSMB2_UPCALL_HEADER)Record;
    PSMB2_UPCALL_PARAMS Params;
    PUCHAR Buffer;
    NTSTATUS Status = SMBC_STATUS_SUCCESS;
    ULONG DataLength = 0, Information = 0, Capacity;
    CHAR Text[64];

    Params = (PSMB2_UPCALL_PARAMS)(Record + Upcall->Params.Offset);
    Capacity = Upcall->DataCapacity;
    /* the record's data section is only DataLength bytes long: completions are built in Buffer */
    Buffer = malloc(Capacity + sizeof(SMB2_CREATE_RESULT));
    if (Buffer == NULL)
    {
        SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_INSUFFICIENT_RESOURCES, 0, NULL, 0);
        return;
    }
    RtlZeroMemory(Buffer, Capacity + sizeof(SMB2_CREATE_RESULT));
    Text[0] = 0;
    g_CurrentOpcode = (LONG)Upcall->Opcode;
    g_CurrentXid = (LONG)Upcall->Xid;
    switch (Upcall->Opcode)
    {
    case SMB2_OP_ECHO:
        memcpy(Buffer, Record + Upcall->Data.Offset, min(Upcall->Data.Length, Capacity));
        SecureZeroMemory(Record + Upcall->Data.Offset, Upcall->Data.Length);
        if (!SmbcMappingsControl(Upcall, Buffer))
            SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_INVALID_PARAMETER, 0, NULL, 0);
        SecureZeroMemory(Buffer, Capacity);
        free(Buffer);
        return;
    case SMB2_OP_CONNECT:
    {
        Status = SmbcEngineConnect(Upcall, (PSMB2_CONNECT_RESULT)Buffer);
        if (Status == SMBC_STATUS_SUCCESS)
            DataLength = sizeof(SMB2_CONNECT_RESULT);
        _snprintf(Text, sizeof(Text) - 1, "connect %.*S", Upcall->Server.Length / 2,
                  (PCWSTR)(Record + Upcall->Server.Offset));
        break;
    }
    case SMB2_OP_CREATE:
        if (Upcall->Params.Offset + sizeof(SMB2_UPCALL_PARAMS) > RecordSize)
        {
            Status = SMBC_STATUS_INVALID_PARAMETER;
            break;
        }
        Status = SmbcEngineCreate(Upcall, &Params->Create, Buffer, Capacity, &Information);
        DataLength = Information <= Capacity ? Information : 0;
        _snprintf(Text, sizeof(Text) - 1, "create %.*S", Upcall->Path.Length / 2,
                  (PCWSTR)(Record + Upcall->Path.Offset));
        break;
    case SMB2_OP_CLOSE:
        Status = SmbcEngineClose(Upcall);
        _snprintf(Text, sizeof(Text) - 1, "close handle %I64u", Upcall->Handle);
        break;
    case SMB2_OP_READ:
        if (Upcall->Params.Offset + sizeof(SMB2_UPCALL_PARAMS) > RecordSize)
        {
            Status = SMBC_STATUS_INVALID_PARAMETER;
            break;
        }
        Status = SmbcEngineRead(Upcall, &Params->Read, Buffer, Capacity, &DataLength);
        Information = DataLength;
        _snprintf(Text, sizeof(Text) - 1, "read offset %I64d length %lu", Params->Read.ByteOffset.QuadPart,
                  Params->Read.Length);
        break;
    case SMB2_OP_QUERY_INFO:
        if (Upcall->Params.Offset + sizeof(SMB2_UPCALL_PARAMS) > RecordSize)
        {
            Status = SMBC_STATUS_INVALID_PARAMETER;
            break;
        }
        Status = SmbcEngineQueryInfo(Upcall, &Params->QueryInfo, Buffer, Capacity, &DataLength);
        Information = DataLength;
        _snprintf(Text, sizeof(Text) - 1, "query info class %lu", Params->QueryInfo.FileInformationClass);
        break;
    case SMB2_OP_QUERY_DIRECTORY:
        if (Upcall->Params.Offset + sizeof(SMB2_UPCALL_PARAMS) > RecordSize)
        {
            Status = SMBC_STATUS_INVALID_PARAMETER;
            break;
        }
        Status = SmbcEngineQueryDirectory(Upcall, &Params->QueryDirectory, Buffer, Capacity, &DataLength);
        Information = DataLength;
        _snprintf(Text, sizeof(Text) - 1, "query directory class %lu flags %lu",
                  Params->QueryDirectory.FileInformationClass, Params->QueryDirectory.Flags);
        break;
    default:
        /* The write path: WRITE, SET_INFO, LOCK, FLUSH and NOTIFY, the
         * opcodes this switch does not know (engine_setinfo.c) */
        Status = SmbcEngineWritePath(Upcall, Params, Buffer, Capacity, &DataLength, &Information,
                                     Text, sizeof(Text));
        break;
    }

    assert(DataLength <= Capacity + sizeof(SMB2_CREATE_RESULT));
    if (!SmbcWriteCompletion(Upcall->Xid, Status, Information, Buffer, DataLength) && Status == SMBC_STATUS_SUCCESS)
    {
        /* nobody waited for it */
        if (Upcall->Opcode == SMB2_OP_CREATE)
            SmbcEngineCloseHandle(((PSMB2_CREATE_RESULT)Buffer)->Handle);
        else
            SmbcEngineTooLate(Upcall, Params);
    }
    SmbcEngineRingAdd(Upcall, Status, Information, Text);
    free(Buffer);
}

/* the request that a CANCEL calls off; the driver waits for a word about some of them */
static ULONGLONG
SmbcCancelXid(PSMB2_UPCALL_HEADER Upcall)
{
    assert(Upcall->Opcode == SMB2_OP_CANCEL);
    return ((PSMB2_UPCALL_PARAMS)((PUCHAR)Upcall + Upcall->Params.Offset))->Cancel.Xid;
}

static VOID
SmbcWorker(PSMBC_WORK_ITEM Item)
{
    PSMBC_WORK Work = CONTAINING_RECORD(Item, SMBC_WORK, Item);
    PSMB2_UPCALL_HEADER Upcall = (PSMB2_UPCALL_HEADER)Work->Upcall;

    TlsSetValue(g_CallSlot, &Work->Call);
    if (Upcall->Opcode == SMB2_OP_CANCEL)
    {
        SmbcCallCancel(SmbcCancelXid(Upcall));
        SmbcWriteCompletion(SmbcCancelXid(Upcall), SMBC_STATUS_CANCELLED, 0, NULL, 0);
    }
    else
        SmbcHandleUpcall(Work->Upcall, Upcall->Size);
    SmbcCallEnd(&Work->Call);
    TlsSetValue(g_CallSlot, NULL);
    free(Work->Upcall);
    free(Work);
}

/* the status file and the ring text for `smbc --status` */
static ULONG
SmbcStatusText(const LUID *LogonId, PUCHAR Buffer, ULONG Capacity)
{
    CHAR *Text;
    ULONG Length;

    Text = malloc(SMBC_RING_SIZE * 192);
    if (Text == NULL)
        return 0;
    Length = SmbcEngineRingDump(LogonId, Text, SMBC_RING_SIZE * 192);
    if (Length > Capacity)
        Length = Capacity;
    memcpy(Buffer, Text, Length);
    free(Text);
    SmbcEngineRingWrite();
    return Length;
}

/* the reader loop: ECHO here, everything else on a worker thread */
static DWORD
EngineLoop(VOID)
{
    PUCHAR UpcallBuffer;
    PSMB2_UPCALL_HEADER Upcall;
    DWORD Returned, Error, Size = SMB2_RDR_MAX_RECORD;

    UpcallBuffer = malloc(Size);
    if (UpcallBuffer == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;

    while (WaitForSingleObject(g_StopEvent, 0) != WAIT_OBJECT_0)
    {
        Returned = 0;
        if (!SmbcIoControl(IOCTL_SMB2_READ, NULL, 0, UpcallBuffer, Size, &Returned))
        {
            Error = GetLastError();
            if (Error == ERROR_NOT_READY)
                break; /* STOP was seen: the driver asks the engine to leave */
            if (Error == ERROR_INSUFFICIENT_BUFFER && Size < SMB2_RDR_MAX_LONG_RECORD)
            {
                PUCHAR Larger = malloc(SMB2_RDR_MAX_LONG_RECORD);

                if (Larger == NULL)
                {
                    Sleep(100);
                    continue;
                }
                free(UpcallBuffer);
                UpcallBuffer = Larger;
                Size = SMB2_RDR_MAX_LONG_RECORD;
                continue;
            }
            /* ERROR_ACCESS_DENIED is STATUS_USER_APC: the alertable wait was interrupted */
            if (Error != ERROR_ACCESS_DENIED)
            {
                SmbcLog("smbc: READ failed with %lu\n", Error);
                break;
            }
            continue;
        }

        Upcall = (PSMB2_UPCALL_HEADER)UpcallBuffer;
        if (Returned < sizeof(SMB2_UPCALL_HEADER) || Upcall->Size != Returned ||
            Upcall->Version != SMB2_RDR_PROTOCOL_VERSION ||
            Upcall->Params.Offset > Returned || Upcall->Params.Length > Returned - Upcall->Params.Offset ||
            Upcall->Data.Offset > Returned || Upcall->Data.Length > Returned - Upcall->Data.Offset)
        {
            SMB2_CANCEL_REQUEST Cancel;

            SmbcLog("smbc: bad upcall record (%lu bytes)\n", Returned);
            Cancel.Size = sizeof(Cancel);
            Cancel.Xid = Upcall->Xid;
            Cancel.Status = SMBC_STATUS_INVALID_PARAMETER;
            Cancel.Reserved = 0;
            Returned = 0;
            SmbcIoControl(IOCTL_SMB2_CANCEL, &Cancel, sizeof(Cancel), NULL, 0, &Returned);
            continue;
        }

        if (Upcall->Opcode == SMB2_OP_ECHO &&
            !SmbcMappingsIsSlow(UpcallBuffer + Upcall->Data.Offset, Upcall->Data.Length))
        {
            PUCHAR Payload = UpcallBuffer + Upcall->Data.Offset;
            ULONG Length = Upcall->Data.Length;

            if (Length == SMBC_STATUS_PAYLOAD_BYTES && memcmp(Payload, SMBC_STATUS_PAYLOAD, Length) == 0)
            {
                Length = SmbcStatusText(&Upcall->LogonId, UpcallBuffer + Upcall->Data.Offset, Upcall->DataCapacity);
                SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_SUCCESS, Length, UpcallBuffer + Upcall->Data.Offset, Length);
                SmbcEngineRingAdd(Upcall, SMBC_STATUS_SUCCESS, Length, "status");
            }
            else if (SmbcMappingsControl(Upcall, UpcallBuffer + Upcall->Data.Offset))
                continue;
            else
            {
                /* the channel test: the payload back */
                SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_SUCCESS, Length, Payload, Length);
                SmbcEngineRingAdd(Upcall, SMBC_STATUS_SUCCESS, Length, "echo");
            }
            continue;
        }

        /* one worker per upcall: the record is copied because the buffer is read into again */
        PSMBC_WORK Work = malloc(sizeof(SMBC_WORK));
        if (Work != NULL)
        {
            Work->Upcall = malloc(Returned);
            if (Work->Upcall != NULL)
            {
                memcpy(Work->Upcall, UpcallBuffer, Returned);
                if (Upcall->Opcode == SMB2_OP_ECHO)
                    SecureZeroMemory(UpcallBuffer + Upcall->Data.Offset, Upcall->Data.Length);
                /* a CANCEL is read after the upcall it calls off, and finds it from here on */
                SmbcCallBegin(&Work->Call, Upcall->Xid);
                Work->Item.Routine = SmbcWorker;
                if (SmbcWorkersRun(&Work->Item))
                    continue;
                SmbcCallEnd(&Work->Call);
                SecureZeroMemory(Work->Upcall, Returned);
                free(Work->Upcall);
            }
            free(Work);
        }
        SecureZeroMemory(UpcallBuffer + Upcall->Data.Offset, Upcall->Data.Length);
        if (Upcall->Opcode == SMB2_OP_CANCEL)
            SmbcWriteCompletion(SmbcCancelXid(Upcall), SMBC_STATUS_CANCELLED, 0, NULL, 0);
        else
            SmbcWriteCompletion(Upcall->Xid, SMBC_STATUS_INSUFFICIENT_RESOURCES, 0, NULL, 0);
    }

    free(UpcallBuffer);
    return NO_ERROR;
}

static DWORD WINAPI
ServiceCtrlHandler(DWORD Code, DWORD EventType, PVOID EventData, PVOID Context)
{
    HANDLE Thread;

    /* Nothing that can block here, and no SetServiceStatus: the SCM holds its database lock until
     * this returns (rpcserver.c:1443-1460) and RSetServiceStatus takes the same lock (:1955).
     * The STOP IOCTL goes from a thread of its own on a handle of its own: on the reader's
     * synchronous handle it waited behind the pending READ. */
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);
    switch (Code)
    {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        SetEvent(g_StopEvent);
        Thread = CreateThread(NULL, 0, SmbcStopHelper, NULL, 0, NULL);
        if (Thread != NULL)
            CloseHandle(Thread);
        break;
    default:
        break;
    }
    return NO_ERROR;
}

static VOID WINAPI
ServiceMain(DWORD Argc, LPTSTR *Argv)
{
    DWORD Version = SMB2_RDR_PROTOCOL_VERSION;
    DWORD Returned = 0;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    g_Status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_Status.dwServiceSpecificExitCode = 0;

    g_StatusHandle = RegisterServiceCtrlHandlerExA(SMBC_SERVICE_NAME, ServiceCtrlHandler, NULL);
    if (g_StatusHandle == NULL)
        return;
    if (!ReportStatus(SERVICE_START_PENDING, NO_ERROR, 3000))
        goto out;

    g_StopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (g_StopEvent == NULL)
        goto out;

    g_Device = CreateFileW(SMB2_RDR_USER_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (g_Device == INVALID_HANDLE_VALUE)
    {
        SmbcLog("smbc: cannot open %s, error %lu\n", SMB2_RDR_USER_DEVICE_NAME_A, GetLastError());
        goto out;
    }

    g_CallSlot = TlsAlloc();
    if (g_CallSlot == TLS_OUT_OF_INDEXES || !SmbcEngineStart())
        goto out;
    SmbcLinkStart();   /* the interface change notifications */

    SmbcLog("smbc: starting the redirector, protocol version %lu\n", Version);
    if (!SmbcIoControl(IOCTL_SMB2_START, &Version, sizeof(Version), NULL, 0, &Returned))
    {
        SmbcLog("smbc: START failed with %lu\n", GetLastError());
        goto out;
    }

    if (!ReportStatus(SERVICE_RUNNING, NO_ERROR, 0))
        goto out;
    SmbcMappingsRestore();
    g_Status.dwWin32ExitCode = EngineLoop();

out:
    /* on any exit the driver stops answering for us; reported from here, not the handler */
    SmbcLog("smbc: leaving the reader loop, stopping (tick %lu)\n", GetTickCount());
    ReportStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);
    SmbcStopRedirector();
    SmbcLinkStop();
    SmbcDiscoveryStop();
    SmbcWorkersStop();
    while (InterlockedCompareExchange(&g_Workers, 0, 0) != 0)
        Sleep(100); /* the workers finish their upcall on the drained channel */
    SmbcEngineStop();
    if (g_Device != INVALID_HANDLE_VALUE)
    {
        CloseHandle(g_Device);
        g_Device = INVALID_HANDLE_VALUE;
    }
    if (g_StopEvent != NULL)
    {
        CloseHandle(g_StopEvent);
        g_StopEvent = NULL;
    }
    SmbcLog("smbc: stopped (tick %lu)\n", GetTickCount());
    ReportStatus(SERVICE_STOPPED, g_Status.dwWin32ExitCode, 0);
}

/* `smbc --status`: the ring of the last upcalls, as the engine's ECHO answer */
static int
SmbcStatus(VOID)
{
    SMB2_ECHO_REQUEST *Request;
    SMB2_ECHO_REPLY *Reply;
    PUCHAR Buffer;
    DWORD Returned = 0;

    Buffer = malloc(sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD);
    if (Buffer == NULL)
        return 1;
    RtlZeroMemory(Buffer, sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD);
    Request = (SMB2_ECHO_REQUEST *)Buffer;
    Request->Size = sizeof(SMB2_ECHO_REQUEST) + SMBC_STATUS_PAYLOAD_BYTES;
    Request->TimeoutMs = 0;
    Request->PayloadLength = SMBC_STATUS_PAYLOAD_BYTES;
    memcpy(Request + 1, SMBC_STATUS_PAYLOAD, SMBC_STATUS_PAYLOAD_BYTES);

    g_Device = CreateFile(SMB2_RDR_USER_DEVICE_NAME_A, GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (g_Device == INVALID_HANDLE_VALUE)
    {
        printf("smbc: cannot open %s, error %lu\n", SMB2_RDR_USER_DEVICE_NAME_A, GetLastError());
        free(Buffer);
        return 1;
    }
    if (!DeviceIoControl(g_Device, IOCTL_SMB2_ECHO, Buffer, Request->Size, Buffer,
                         sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD, &Returned, NULL))
    {
        printf("smbc: status request failed with %lu\n", GetLastError());
        CloseHandle(g_Device);
        g_Device = INVALID_HANDLE_VALUE;
        free(Buffer);
        return 1;
    }
    Reply = (SMB2_ECHO_REPLY *)Buffer;
    printf("%.*s", (int)Reply->PayloadLength, (PCHAR)(Reply + 1));
    CloseHandle(g_Device);
    g_Device = INVALID_HANDLE_VALUE;
    free(Buffer);
    return 0;
}

int main(int argc, char **argv)
{
    SERVICE_TABLE_ENTRY DispatchTable[] =
    {
        { SMBC_SERVICE_NAME, (LPSERVICE_MAIN_FUNCTION)ServiceMain },
        { NULL, NULL }
    };
    int Result;

    if (argc > 1 && strcmp(argv[1], "--status") == 0)
        return SmbcStatus();
    if (argc > 1 && SmbcServersConsole(argc, argv, &Result))
        return Result;

    if (!StartServiceCtrlDispatcher(DispatchTable))
    {
        SmbcLog("smbc: StartServiceCtrlDispatcher failed with %lu (the engine is started by the service control manager)\n",
                GetLastError());
        return 1;
    }
    return 0;
}
