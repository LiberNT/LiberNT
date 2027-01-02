/*
 * PROJECT:         ReactOS EventLog Service
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            base/services/eventlog/logport.c
 * PURPOSE:         LPC Port Interface support
 * COPYRIGHT:       Copyright 2002 Eric Kohl
 *                  Copyright 2005 Saveliy Tretiakov
 */

/* INCLUDES *****************************************************************/

#include "eventlog.h"
#include <ndk/lpcfuncs.h>
#include <iolog/iolog.h>

#define NDEBUG
#include <debug.h>

/* GLOBALS ******************************************************************/

static HANDLE ConnectPortHandle = NULL;
static HANDLE MessagePortHandle = NULL;
extern BOOL onLiveCD;

/* Writing to a failing disk reports one more I/O error to this port: wait this long before the same error is written again */
#define WRITE_RETRY_DELAY 1000
#define FAILED_ERRORS_MAX 8
static ULONGLONG WriteRetryTime = 0;
static ULONG FailedErrors[FAILED_ERRORS_MAX];
static ULONG FailedErrorCount = 0;

/* FUNCTIONS ****************************************************************/

NTSTATUS WINAPI PortThreadRoutine(PVOID Param)
{
    NTSTATUS Status = STATUS_SUCCESS;

    Status = InitLogPort();
    if (!NT_SUCCESS(Status))
        return Status;

    while (NT_SUCCESS(Status))
        Status = ProcessPortMessage();

    if (ConnectPortHandle != NULL)
        NtClose(ConnectPortHandle);

    if (MessagePortHandle != NULL)
        NtClose(MessagePortHandle);

    return Status;
}

NTSTATUS InitLogPort(VOID)
{
    NTSTATUS Status;
    UNICODE_STRING PortName = RTL_CONSTANT_STRING(ELF_PORT_NAME);
    OBJECT_ATTRIBUTES ObjectAttributes;
    ALPC_PORT_ATTRIBUTES PortAttributes;
    union
    {
        PORT_MESSAGE Header;
        UCHAR Buffer[PORT_MAXIMUM_MESSAGE_LENGTH];
    } Request;
    SIZE_T BufferLength;

    ConnectPortHandle = NULL;
    MessagePortHandle = NULL;

    InitializeObjectAttributes(&ObjectAttributes, &PortName, 0, NULL, NULL);

    RtlZeroMemory(&PortAttributes, sizeof(PortAttributes));
    PortAttributes.MaxMessageLength = PORT_MAXIMUM_MESSAGE_LENGTH;
    PortAttributes.MaxPoolUsage = 2 * PAGE_SIZE;
    PortAttributes.SecurityQos.Length = sizeof(PortAttributes.SecurityQos);
    PortAttributes.SecurityQos.ImpersonationLevel = SecurityIdentification;
    PortAttributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Status = NtAlpcCreatePort(&ConnectPortHandle, &ObjectAttributes, &PortAttributes);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtAlpcCreatePort() failed (Status %lx)\n", Status);
        goto ByeBye;
    }

    do
    {
        BufferLength = sizeof(Request);
        Status = NtAlpcSendWaitReceivePort(ConnectPortHandle,
                                           0,
                                           NULL,
                                           NULL,
                                           &Request.Header,
                                           &BufferLength,
                                           NULL,
                                           NULL);
    } while (NT_SUCCESS(Status) &&
             ((Request.Header.u2.s2.Type & ~(LPC_CONTINUATION_REQUIRED | LPC_NO_IMPERSONATE | LPC_KERNELMODE_MESSAGE)) != LPC_CONNECTION_REQUEST));
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtAlpcSendWaitReceivePort() failed (Status %lx)\n", Status);
        goto ByeBye;
    }

    Status = NtAlpcAcceptConnectPort(&MessagePortHandle,
                                     ConnectPortHandle,
                                     0,
                                     NULL,
                                     NULL,
                                     NULL,
                                     &Request.Header,
                                     NULL,
                                     TRUE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtAlpcAcceptConnectPort() failed (Status %lx)\n", Status);
        goto ByeBye;
    }

ByeBye:
    if (!NT_SUCCESS(Status))
    {
        if (ConnectPortHandle != NULL)
            NtClose(ConnectPortHandle);

        if (MessagePortHandle != NULL)
            NtClose(MessagePortHandle);
    }
    return Status;
}

/* Every offset and length in an I/O error message comes from a driver, so each is checked against what arrived */
static BOOLEAN
ParseIoErrorMessage(
    _In_ PIO_ERROR_LOG_MESSAGE ErrorMessage,
    _In_ ULONG Length,
    _Out_ PUNICODE_STRING SourceName,
    _Out_ PWSTR *Strings,
    _Out_ PUSHORT NumberOfStrings,
    _Out_ PULONG DataSize)
{
    PIO_ERROR_LOG_PACKET Packet = &ErrorMessage->EntryData;
    ULONG PacketLength, Offset, End;
    USHORT Count = 0;

    RtlInitEmptyUnicodeString(SourceName, NULL, 0);
    *Strings = NULL;
    *NumberOfStrings = 0;
    *DataSize = 0;

    if (Length < FIELD_OFFSET(IO_ERROR_LOG_MESSAGE, EntryData) + FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData))
        return FALSE;
    PacketLength = Length - FIELD_OFFSET(IO_ERROR_LOG_MESSAGE, EntryData);

    *DataSize = FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData) +
                min((ULONG)Packet->DumpDataSize, PacketLength - FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData));

    if (ErrorMessage->DriverNameLength >= sizeof(WCHAR) &&
        ErrorMessage->DriverNameOffset <= Length &&
        ErrorMessage->DriverNameLength <= Length - ErrorMessage->DriverNameOffset)
    {
        SourceName->Buffer = (PWSTR)((PUCHAR)ErrorMessage + ErrorMessage->DriverNameOffset);
        SourceName->Length = ErrorMessage->DriverNameLength & ~(sizeof(WCHAR) - 1);
        if (SourceName->Buffer[SourceName->Length / sizeof(WCHAR) - 1] == UNICODE_NULL)
            SourceName->Length -= sizeof(WCHAR);
        SourceName->MaximumLength = SourceName->Length;
    }

    /* IO_ERROR_LOG_PACKET.StringOffset counts from the start of the packet; a string must end inside the message */
    Offset = Packet->StringOffset;
    while (Count < Packet->NumberOfStrings && Offset < PacketLength)
    {
        for (End = Offset;
             End + sizeof(WCHAR) <= PacketLength && *(PWSTR)((PUCHAR)Packet + End) != UNICODE_NULL;
             End += sizeof(WCHAR))
        {
        }
        if (End + sizeof(WCHAR) > PacketLength)
            break;
        if (Count == 0)
            *Strings = (PWSTR)((PUCHAR)Packet + Offset);
        Count++;
        Offset = End + sizeof(WCHAR);
    }
    *NumberOfStrings = Count;
    return TRUE;
}

/* The other failures of LogfWriteRecord come from the log itself and report no I/O error */
static BOOLEAN
IsFileFailure(
    _In_ NTSTATUS Status)
{
    return !NT_SUCCESS(Status) &&
           Status != STATUS_LOG_FILE_FULL &&
           Status != STATUS_NO_MEMORY &&
           Status != STATUS_ACCESS_DENIED &&
           Status != STATUS_INVALID_PARAMETER;
}

/* The error code, the driver and the strings, which name the device */
static ULONG
GetErrorIdentity(
    _In_ NTSTATUS ErrorCode,
    _In_ PCUNICODE_STRING SourceName,
    _In_opt_ PCWSTR Strings,
    _In_ USHORT NumberOfStrings)
{
    ULONG Hash = (ULONG)ErrorCode;
    ULONG Index;

    for (Index = 0; Index < SourceName->Length / sizeof(WCHAR); Index++)
        Hash = (Hash ^ SourceName->Buffer[Index]) * 0x01000193;
    while (NumberOfStrings != 0)
    {
        Hash = (Hash ^ *Strings) * 0x01000193;
        if (*Strings++ == UNICODE_NULL)
            NumberOfStrings--;
    }
    return Hash;
}

/* With no room for one more error all of them wait, so a failing disk never gets more than a few attempts at a time */
static BOOLEAN
IsWaitingError(
    _In_ ULONG Identity)
{
    ULONG Index;

    if (GetTickCount64() >= WriteRetryTime)
        return FALSE;
    for (Index = 0; Index < FailedErrorCount; Index++)
    {
        if (FailedErrors[Index] == Identity)
            return TRUE;
    }
    return FailedErrorCount == FAILED_ERRORS_MAX;
}

static VOID
KeepFailedError(
    _In_ ULONG Identity)
{
    ULONGLONG Now = GetTickCount64();

    if (Now >= WriteRetryTime)
    {
        FailedErrorCount = 0;
        WriteRetryTime = Now + WRITE_RETRY_DELAY;
    }
    if (FailedErrorCount < FAILED_ERRORS_MAX)
        FailedErrors[FailedErrorCount++] = Identity;
}

NTSTATUS ProcessPortMessage(VOID)
{
    NTSTATUS Status;
    PLOGFILE SystemLog = NULL;
    ULONG Identity;
    UCHAR Buffer[PORT_MAXIMUM_MESSAGE_LENGTH]; // IO_ERROR_LOG_MESSAGE_LENGTH
    PELF_API_MSG Message = (PELF_API_MSG)Buffer;
    PIO_ERROR_LOG_MESSAGE ErrorMessage;
    PEVENTLOGRECORD LogBuffer;
    SIZE_T RecSize;
    ULONG Time;
    USHORT EventType;
    UNICODE_STRING SourceName, ComputerName;
    PWSTR Strings;
    USHORT NumberOfStrings;
    ULONG DataSize;
    DWORD dwComputerNameLength;
    WCHAR szComputerName[MAX_COMPUTERNAME_LENGTH + 1];
    SIZE_T BufferLength;
    ULONG MessageType;

    DPRINT("ProcessPortMessage() called\n");

    SystemLog = LogfListItemByName(L"System");

    while (TRUE)
    {
        BufferLength = sizeof(Buffer);
        Status = NtAlpcSendWaitReceivePort(MessagePortHandle,
                                           0,
                                           NULL,
                                           NULL,
                                           &Message->Header,
                                           &BufferLength,
                                           NULL,
                                           NULL);

        if (!NT_SUCCESS(Status))
        {
            DPRINT1("NtAlpcSendWaitReceivePort() failed (Status %lx)\n", Status);
            break;
        }

        if (Status != STATUS_SUCCESS)
            continue;

        DPRINT("Received message\n");

        MessageType = Message->Header.u2.s2.Type &
                      ~(LPC_CONTINUATION_REQUIRED | LPC_NO_IMPERSONATE | LPC_KERNELMODE_MESSAGE);

        if (MessageType == LPC_PORT_CLOSED)
        {
            DPRINT("Port closed\n");
            return STATUS_SUCCESS;
        }

        if (MessageType == LPC_REQUEST)
        {
            DPRINT("Received request\n");
        }
        else if (MessageType == LPC_DATAGRAM)
        {
            DPRINT("Received datagram (%u bytes)\n", Message->Header.u1.s1.DataLength);
            ErrorMessage = &Message->IoErrorMessage;

            // ASSERT(ErrorMessage->Type == IO_TYPE_ERROR_MESSAGE);

            if (!ParseIoErrorMessage(ErrorMessage,
                                     min((ULONG)Message->Header.u1.s1.DataLength,
                                         (ULONG)(sizeof(Buffer) - FIELD_OFFSET(ELF_API_MSG, IoErrorMessage))),
                                     &SourceName,
                                     &Strings,
                                     &NumberOfStrings,
                                     &DataSize))
            {
                DPRINT1("Dropping a malformed I/O error message (%u bytes)\n", Message->Header.u1.s1.DataLength);
                continue;
            }

            Identity = GetErrorIdentity(ErrorMessage->EntryData.ErrorCode, &SourceName, Strings, NumberOfStrings);
            if (IsWaitingError(Identity))
                continue;

            dwComputerNameLength = ARRAYSIZE(szComputerName);
            if (!GetComputerNameW(szComputerName, &dwComputerNameLength))
                szComputerName[0] = L'\0';

            RtlInitUnicodeString(&ComputerName, szComputerName);

            RtlTimeToSecondsSince1970(&ErrorMessage->TimeStamp, &Time);

            /* Set the event type based on the error code severity */
            EventType = (USHORT)(ErrorMessage->EntryData.ErrorCode >> 30);
            if (EventType == STATUS_SEVERITY_SUCCESS)
            {
                EventType = EVENTLOG_SUCCESS;
            }
            else if (EventType == STATUS_SEVERITY_INFORMATIONAL) // NT_INFORMATION
            {
                EventType = EVENTLOG_INFORMATION_TYPE;
            }
            else if (EventType == STATUS_SEVERITY_WARNING)       // NT_WARNING
            {
                EventType = EVENTLOG_WARNING_TYPE;
            }
            else if (EventType == STATUS_SEVERITY_ERROR)         // NT_ERROR
            {
                EventType = EVENTLOG_ERROR_TYPE;
            }
            else
            {
                /* Unknown severity, set to error */
                EventType = EVENTLOG_ERROR_TYPE;
            }

            /*
             * The data being saved consists of the IO_ERROR_LOG_PACKET structure
             * header, plus the additional raw data from the driver.
             */
            LogBuffer = LogfAllocAndBuildNewRecord(
                            &RecSize,
                            Time,
                            EventType,
                            ErrorMessage->EntryData.EventCategory,
                            ErrorMessage->EntryData.ErrorCode,
                            &SourceName,
                            &ComputerName,
                            0,
                            NULL,
                            NumberOfStrings,
                            Strings,
                            DataSize,
                            (PVOID)&ErrorMessage->EntryData);
            if (LogBuffer == NULL)
            {
                DPRINT1("LogfAllocAndBuildNewRecord failed!\n");
                // return STATUS_NO_MEMORY;
                continue;
            }

            if (!onLiveCD && SystemLog)
            {
                Status = LogfWriteRecord(SystemLog, LogBuffer, RecSize);
                if (!NT_SUCCESS(Status))
                {
                    DPRINT1("ERROR writing to event log `%S' (Status 0x%08lx)\n",
                            SystemLog->LogName, Status);
                    if (IsFileFailure(Status))
                        KeepFailedError(Identity);
                }
            }
            else
            {
                DPRINT1("\n--- EVENTLOG RECORD ---\n");
                PRINT_RECORD(LogBuffer);
                DPRINT1("\n");
            }

            LogfFreeRecord(LogBuffer);
        }
    }

    return Status;
}
