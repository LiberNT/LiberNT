# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     VMBus protocol negotiation against hosts of every protocol version
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
vmbus = pathlib.Path(args.root) / 'drivers/bus/vmbus'
header = (vmbus / 'vmbus.h').read_text()
bus_source = (vmbus / 'vmbus.c').read_text()
hv_source = (vmbus / 'hv.c').read_text()

definitions = header[header.index('#define HVCALL_POST_MESSAGE'):header.index('typedef struct _VMBUS_MSG_OFFER_CHANNEL')]
versions = bus_source[bus_source.index('static const ULONG VmbusVersions[]'):]
versions = versions[:versions.index(';') + 1]


def function(source, name):
    start = source.index('NTSTATUS\n' + name + '(')
    end = source.index('{', start)
    depth = 1
    end += 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t ULONG64;
typedef int64_t LONGLONG;
typedef void VOID, *PVOID;
typedef union { LONGLONG QuadPart; } PHYSICAL_ADDRESS, LARGE_INTEGER;
typedef struct { int Signaled; } KEVENT;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define _In_reads_bytes_(x)
#define _Out_writes_bytes_opt_(x)
#define KernelMode 0
#define Executive 0
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_TIMEOUT ((NTSTATUS)0x00000102)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_CONNECTION_INVALID ((NTSTATUS)0xC000023A)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define DPRINT1(...) ((void)0)
#define PAGE_SIZE 4096
#define min(a, b) ((a) < (b) ? (a) : (b))
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
@DEFINITIONS@
typedef struct _HV_POST_MESSAGE_INPUT_ALIGNED { HV_POST_MESSAGE_INPUT Input; } HV_POST_MESSAGE_INPUT_ALIGNED;
typedef struct _VMBUS_FDO_EXTENSION
{
    PHV_POST_MESSAGE_INPUT PostInput;
    PHYSICAL_ADDRESS PostInputPa;
    PVOID MonitorPages;
    PVOID InterruptPage;
    ULONG VpIndex;
    ULONG Version;
    ULONG MessageConnectionId;
    KEVENT OffersEvent;
    BOOLEAN Connected;
} VMBUS_FDO_EXTENSION, *PVMBUS_FDO_EXTENSION;
static const char *Scenario;
static ULONG HostVersion;
static ULONG HostAnswers, HostSelected;
static ULONG Contacts, OffersRequested, RefusedPosts;
static ULONG Requested[16];
static BOOLEAN ResponsePending;
static VMBUS_MSG_VERSION_RESPONSE PendingResponse;
static HV_POST_MESSAGE_INPUT PostPage;
static UCHAR Monitor[2 * PAGE_SIZE], Interrupt[PAGE_SIZE];
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address) { PHYSICAL_ADDRESS Pa; Pa.QuadPart = (LONGLONG)(uintptr_t)Address; return Pa; }
static void KeClearEvent(KEVENT *Event) { Event->Signaled = 0; }
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, LARGE_INTEGER *Timeout) { (void)Object; (void)Reason; (void)Mode; (void)Alertable; (void)Timeout; return STATUS_SUCCESS; }
static NTSTATUS KeDelayExecutionThread(int Mode, BOOLEAN Alertable, LARGE_INTEGER *Delay) { (void)Mode; (void)Alertable; (void)Delay; return STATUS_SUCCESS; }
static void VmbusControlBegin(PVMBUS_FDO_EXTENSION Bus, ULONG Type, ULONG Key) { (void)Bus; (void)Type; (void)Key; ResponsePending = FALSE; }
static void VmbusControlEnd(PVMBUS_FDO_EXTENSION Bus) { (void)Bus; }
static NTSTATUS VmbusControlWait(PVMBUS_FDO_EXTENSION Bus, PVOID Response, ULONG Size)
{
    (void)Bus;
    if (!ResponsePending)
        return STATUS_IO_TIMEOUT;
    memcpy(Response, &PendingResponse, min(Size, (ULONG)sizeof(PendingResponse)));
    return STATUS_SUCCESS;
}
/* The host: connection 4 exists only from protocol 5.0; a version is accepted up to the host's own */
static ULONG64 HvHypercallPage(ULONG64 Code, ULONG64 Input, ULONG64 Output)
{
    PHV_POST_MESSAGE_INPUT Post = (PHV_POST_MESSAGE_INPUT)(uintptr_t)Input;
    const VMBUS_MSG_HEADER *Header = (const VMBUS_MSG_HEADER *)Post->Payload;
    const VMBUS_MSG_INITIATE_CONTACT *Contact = (const VMBUS_MSG_INITIATE_CONTACT *)Post->Payload;
    (void)Output;
    CHECK(Code == HVCALL_POST_MESSAGE);
    CHECK(Post->MessageType == VMBUS_POST_MESSAGE_TYPE);
    if (Post->ConnectionId != VMBUS_MESSAGE_CONNECTION_ID && Post->ConnectionId != HostSelected &&
        !(Post->ConnectionId == VMBUS_MESSAGE_CONNECTION_ID_4 && HostVersion >= VMBUS_VERSION_WIN10_V5))
    {
        RefusedPosts++;
        return HV_STATUS_INVALID_CONNECTION_ID;
    }
    if (Header->MessageType == VMBUS_MSGTYPE_REQUEST_OFFERS)
    {
        OffersRequested++;
        return HV_STATUS_SUCCESS;
    }
    CHECK(Header->MessageType == VMBUS_MSGTYPE_INITIATE_CONTACT);
    CHECK(Post->PayloadSize == sizeof(VMBUS_MSG_INITIATE_CONTACT));
    CHECK(Contacts < RTL_NUMBER_OF(Requested));
    CHECK((Contact->VersionRequested >= VMBUS_VERSION_WIN10_V5) == (Post->ConnectionId == VMBUS_MESSAGE_CONNECTION_ID_4));
    Requested[Contacts++] = Contact->VersionRequested;
    if (!HostAnswers)
        return HV_STATUS_SUCCESS;
    memset(&PendingResponse, 0, sizeof(PendingResponse));
    PendingResponse.Header.MessageType = VMBUS_MSGTYPE_VERSION_RESPONSE;
    PendingResponse.VersionSupported = Contact->VersionRequested <= HostVersion;
    if (PendingResponse.VersionSupported && Contact->VersionRequested >= VMBUS_VERSION_WIN10_V5)
        HostSelected = 7;
    PendingResponse.SelectedVersionOrConnectionId = HostSelected;
    ResponsePending = TRUE;
    return HV_STATUS_SUCCESS;
}
@VERSIONS@
@HVPOST@
@SENDCONTROL@
@CONNECT@
static NTSTATUS Run(const char *Name, ULONG Host, ULONG Answers, VMBUS_FDO_EXTENSION *Bus)
{
    Scenario = Name;
    HostVersion = Host;
    HostAnswers = Answers;
    Contacts = OffersRequested = RefusedPosts = HostSelected = 0;
    memset(Requested, 0, sizeof(Requested));
    memset(Bus, 0, sizeof(*Bus));
    Bus->PostInput = &PostPage;
    Bus->PostInputPa.QuadPart = (LONGLONG)(uintptr_t)&PostPage;
    Bus->MonitorPages = Monitor;
    Bus->InterruptPage = Interrupt;
    return VmbusConnect(Bus);
}
int main(void)
{
    VMBUS_FDO_EXTENSION Bus;
    NTSTATUS Status;

    Status = Run("host 5.2", VMBUS_VERSION_WIN10_V5_2, TRUE, &Bus);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Bus.Version == VMBUS_VERSION_WIN10_V5_2);
    CHECK(Bus.MessageConnectionId == 7);
    CHECK(Contacts == 1);
    CHECK(RefusedPosts == 0);
    CHECK(OffersRequested == 1);
    CHECK(Bus.Connected);

    Status = Run("host 5.0", VMBUS_VERSION_WIN10_V5, TRUE, &Bus);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Bus.Version == VMBUS_VERSION_WIN10_V5);
    CHECK(Contacts == 3);
    CHECK(RefusedPosts == 0);

    Status = Run("host 4.0", VMBUS_VERSION_WIN10, TRUE, &Bus);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Bus.Version == VMBUS_VERSION_WIN10);
    CHECK(Bus.MessageConnectionId == VMBUS_MESSAGE_CONNECTION_ID);
    CHECK(RefusedPosts == 3);
    CHECK(Contacts == 2);
    CHECK(Requested[0] == VMBUS_VERSION_WIN10_RS3);
    CHECK(Requested[1] == VMBUS_VERSION_WIN10);
    CHECK(OffersRequested == 1);
    CHECK(Bus.Connected);

    Status = Run("host 2.4", VMBUS_VERSION_WIN8, TRUE, &Bus);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Bus.Version == VMBUS_VERSION_WIN8);
    CHECK(Bus.MessageConnectionId == VMBUS_MESSAGE_CONNECTION_ID);
    CHECK(RefusedPosts == 3);
    CHECK(Contacts == 4);

    Status = Run("host 2.0", 0x00020000, TRUE, &Bus);
    CHECK(Status == STATUS_NOT_SUPPORTED);
    CHECK(Bus.Version == 0);
    CHECK(OffersRequested == 0);
    CHECK(!Bus.Connected);

    Status = Run("silent host", VMBUS_VERSION_WIN10_V5_2, FALSE, &Bus);
    CHECK(Status == STATUS_IO_TIMEOUT);
    CHECK(Contacts == 1);
    CHECK(Bus.Version == 0);
    CHECK(OffersRequested == 0);
    CHECK(!Bus.Connected);

    puts("vmbus version negotiation: all scenarios passed");
    return 0;
}
'''
fixture = (fixture.replace('@DEFINITIONS@', definitions)
           .replace('@VERSIONS@', versions)
           .replace('@HVPOST@', function(hv_source, 'HvPostMessage'))
           .replace('@SENDCONTROL@', function(bus_source, 'VmbusSendControl'))
           .replace('@CONNECT@', function(bus_source, 'VmbusConnect')))
with tempfile.TemporaryDirectory() as work:
    c = pathlib.Path(work) / 'vmbus-version.c'
    exe = pathlib.Path(work) / 'vmbus-version'
    c.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(exe), str(c)], check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
