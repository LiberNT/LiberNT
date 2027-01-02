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
#define KEPT_ERRORS 8
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

BOOL onLiveCD = FALSE;

static LOGFILE Log;
static UCHAR Record[sizeof(EVENTLOGRECORD)];
static const char *Case = "";
static unsigned Checks, Failures, Queued, Received, Writes, Written, Records;
static ULONGLONG Clock;
static NTSTATUS DiskStatus;
static BOOL DiskReports;
/* The errors a test sends, then the ones of the failing disk; Step tells the sent ones apart */
static unsigned Sent;
static NTSTATUS SentError = STATUS_IO_DEVICE_ERROR;
static ULONG Step;
static const WCHAR *SentDevice = L"";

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
    PIO_ERROR_LOG_PACKET Packet = &Message->IoErrorMessage.EntryData;
    ULONG DataLength = FIELD_OFFSET(IO_ERROR_LOG_MESSAGE, EntryData) + sizeof(IO_ERROR_LOG_PACKET) + 4 * sizeof(WCHAR);

    if (Queued == 0 || Received == MESSAGE_LIMIT)
        return STATUS_PORT_DISCONNECTED;
    Queued--;
    Received++;
    memset(Message, 0, FIELD_OFFSET(ELF_API_MSG, IoErrorMessage) + DataLength);
    Message->Header.u1.s1.DataLength = (CSHORT)DataLength;
    Message->Header.u2.s2.Type = LPC_DATAGRAM;
    Packet->ErrorCode = STATUS_IO_DEVICE_ERROR;
    if (Sent != 0)
    {
        Sent--;
        Packet->ErrorCode = SentError;
        SentError += Step;
        if (SentDevice[0] != UNICODE_NULL)
        {
            Packet->NumberOfStrings = 1;
            Packet->StringOffset = sizeof(IO_ERROR_LOG_PACKET);
            *(PWSTR)((PUCHAR)Packet + Packet->StringOffset) = SentDevice[0];
        }
    }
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
    Queued = Sent = Count;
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

    Case = "another error during the wait";
    DiskReports = FALSE;
    for (Index = 0; Index < 2; Index++)
    {
        Clock += 1000;
        SentError = STATUS_IO_DEVICE_ERROR;
        DiskStatus = STATUS_IO_DEVICE_ERROR;
        Deliver(1);
        CHECK(Writes == 1);
        DiskStatus = STATUS_SUCCESS;
        Clock += Index == 0 ? 1 : 999;
        Deliver(1);
        CHECK(Writes == 0);
        SentError = STATUS_DEVICE_NOT_READY;
        Deliver(2);
        CHECK(Written == 2);
        SentError = STATUS_IO_DEVICE_ERROR;
        SentDevice = L"1";
        Deliver(1);
        CHECK(Written == 1);
        SentDevice = L"";
    }

    Case = "many errors on a failing disk";
    Clock += 1000;
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    DiskReports = TRUE;
    SentError = STATUS_DEVICE_NOT_READY;
    Deliver(1);
    CHECK(Writes == 2);
    CHECK(Received == 3);
    SentError = STATUS_DEVICE_NOT_READY + 1;
    Step = 1;
    Deliver(40);
    CHECK(Writes != 0 && Writes < 10);
    CHECK(Received < MESSAGE_LIMIT);
    Step = 0;

    Case = "the last error that is kept apart";
    DiskReports = FALSE;
    for (Index = KEPT_ERRORS - 1; Index <= KEPT_ERRORS; Index++)
    {
        Clock += 1000;
        DiskStatus = STATUS_IO_DEVICE_ERROR;
        SentError = STATUS_DEVICE_NOT_READY + 1;
        Step = 1;
        Deliver(Index);
        CHECK(Writes == Index);
        Step = 0;
        DiskStatus = STATUS_SUCCESS;
        SentError = STATUS_DEVICE_NOT_READY;
        Clock += 1;
        Deliver(1);
        CHECK(Written == (Index < KEPT_ERRORS));
        Clock += 998;
        Deliver(1);
        CHECK(Written == (Index < KEPT_ERRORS));
        Clock += 1;
        Deliver(1);
        CHECK(Written == 1);
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
