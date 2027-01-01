/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A System log on a failing disk does not report its own failed writes over and over
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "base/services/eventlog/logport.c"
#include <stdio.h>
#include <string.h>

#define MESSAGE_LIMIT 100
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

BOOL onLiveCD = FALSE;

static LOGFILE Log;
static UCHAR Record[sizeof(EVENTLOGRECORD)];
static const char *Case = "";
static unsigned Checks, Failures, Queued, Received, Writes, Written, Records;
static ULONGLONG Clock;
static NTSTATUS DiskStatus;
static BOOL DiskReports;

ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }

BOOL WINAPI GetComputerNameW(LPWSTR Name, LPDWORD Length)
{
    Name[0] = UNICODE_NULL;
    *Length = 0;
    return TRUE;
}

BOOLEAN NTAPI RtlTimeToSecondsSince1970(PLARGE_INTEGER Time, PULONG Seconds)
{
    *Seconds = 0;
    return TRUE;
}

NTSTATUS NTAPI NtClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI NtAlpcCreatePort(PHANDLE Port, POBJECT_ATTRIBUTES Attributes, PALPC_PORT_ATTRIBUTES PortAttributes)
{
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI NtAlpcAcceptConnectPort(PHANDLE Port, HANDLE ConnectionPort, ULONG Flags, POBJECT_ATTRIBUTES Attributes,
                                       PALPC_PORT_ATTRIBUTES PortAttributes, PVOID Context, PPORT_MESSAGE Request,
                                       PALPC_MESSAGE_ATTRIBUTES MessageAttributes, BOOLEAN Accept)
{
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI NtAlpcSendWaitReceivePort(HANDLE Port, ULONG Flags, PPORT_MESSAGE Send,
                                         PALPC_MESSAGE_ATTRIBUTES SendAttributes, PPORT_MESSAGE Receive,
                                         PSIZE_T Length, PALPC_MESSAGE_ATTRIBUTES ReceiveAttributes,
                                         PLARGE_INTEGER Timeout)
{
    PELF_API_MSG Message = (PELF_API_MSG)Receive;
    ULONG DataLength = FIELD_OFFSET(IO_ERROR_LOG_MESSAGE, EntryData) + sizeof(IO_ERROR_LOG_PACKET);

    if (Queued == 0 || Received == MESSAGE_LIMIT)
        return STATUS_PORT_DISCONNECTED;
    Queued--;
    Received++;
    memset(Message, 0, FIELD_OFFSET(ELF_API_MSG, IoErrorMessage) + DataLength);
    Message->Header.u1.s1.DataLength = (CSHORT)DataLength;
    Message->Header.u2.s2.Type = LPC_DATAGRAM;
    Message->IoErrorMessage.EntryData.ErrorCode = STATUS_IO_DEVICE_ERROR;
    return STATUS_SUCCESS;
}

PLOGFILE LogfListItemByName(LPCWSTR Name) { return &Log; }

PEVENTLOGRECORD LogfAllocAndBuildNewRecord(PSIZE_T Size, ULONG Time, USHORT Type, USHORT Category, ULONG EventId,
                                           PUNICODE_STRING SourceName, PUNICODE_STRING ComputerName, ULONG SidLength,
                                           PSID Sid, USHORT StringCount, PWSTR Strings, ULONG DataSize, PVOID Data)
{
    Records++;
    *Size = sizeof(Record);
    return (PEVENTLOGRECORD)Record;
}

VOID PRINT_RECORD(PEVENTLOGRECORD Printed) { CHECK(FALSE); }

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

LOGICAL NTAPI RtlFreeHeap(HANDLE Heap, ULONG Flags, PVOID Memory)
{
    CHECK(Memory == Record);
    Records--;
    return TRUE;
}

NTSTATUS LogfWriteRecord(PLOGFILE LogFile, PEVENTLOGRECORD Entry, SIZE_T Size)
{
    CHECK(LogFile == &Log);
    Writes++;
    if (!NT_SUCCESS(DiskStatus))
        Queued += DiskReports;
    else
        Written++;
    return DiskStatus;
}

static void Deliver(unsigned Count)
{
    Queued = Count;
    Received = Writes = Written = 0;
    CHECK(ProcessPortMessage() == STATUS_PORT_DISCONNECTED);
    CHECK(Records == 0);
}

int main(void)
{
    static const NTSTATUS OtherFailures[] = { STATUS_LOG_FILE_FULL, STATUS_NO_MEMORY, STATUS_ACCESS_DENIED,
                                              STATUS_INVALID_PARAMETER };
    unsigned Index;

    Case = "working disk";
    Clock = 5000;
    DiskStatus = STATUS_SUCCESS;
    Deliver(3);
    CHECK(Written == 3);

    Case = "failing disk";
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    DiskReports = TRUE;
    Deliver(1);
    CHECK(Writes == 1);
    CHECK(Received == 2);

    Case = "errors right after the failure";
    Deliver(5);
    CHECK(Writes == 0);
    CHECK(Received == 5);
    Clock += 999;
    Deliver(1);
    CHECK(Writes == 0);

    Case = "disk still failing a second later";
    Clock += 1;
    Deliver(1);
    CHECK(Writes == 1);
    CHECK(Received == 2);

    Case = "disk works again";
    Clock += 1000;
    DiskStatus = STATUS_SUCCESS;
    Deliver(4);
    CHECK(Writes == 4);
    CHECK(Written == 4);

    Case = "failure without a disk error";
    DiskReports = FALSE;
    for (Index = 0; Index < sizeof(OtherFailures) / sizeof(OtherFailures[0]); Index++)
    {
        DiskStatus = OtherFailures[Index];
        Deliver(2);
        CHECK(Writes == 2);
        DiskStatus = STATUS_SUCCESS;
        Deliver(1);
        CHECK(Written == 1);
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
