# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that nothing reached with interrupts off or a spin lock held lives in paged pool
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define IN
#define OUT
#define NTAPI
#define EXPORT
#define VOID void
#define TRUE 1
#define FALSE 0
#define ASSERT assert
#define UNICODE_NULL 0
#define MAXULONGLONG UINT64_MAX
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PRIVILEGE_NOT_HELD ((NTSTATUS)0xC0000061)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define PAGED_CODE() assert(!Locked)
typedef void *PVOID, *HANDLE, *NDIS_HANDLE;
typedef char CHAR, *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, KIRQL;
typedef unsigned short USHORT, WCHAR, *PWSTR, *PWCHAR;
typedef unsigned int UINT, *PUINT, ULONG, *PULONG, UINT32;
typedef int LONG, NTSTATUS, NDIS_STATUS, *PNDIS_STATUS;
typedef uint64_t UINT64;
typedef uintptr_t ULONG_PTR, KSPIN_LOCK, *PKSPIN_LOCK;
typedef signed char KPROCESSOR_MODE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING, NDIS_STRING, *PNDIS_STRING;
typedef struct { USHORT Length, MaximumLength; PCHAR Buffer; } OEM_STRING;
enum { NonPagedPool, PagedPool };
enum { KernelMode, UserMode };

static struct { void *Base; size_t Size; int Paged; } Blocks[64];
static int Locked;
static size_t PageSize;

static void SetPagedAccess(int Protection)
{
    for (size_t i = 0; i < 64; i++)
        if (Blocks[i].Base && Blocks[i].Paged)
            assert(!mprotect(Blocks[i].Base, Blocks[i].Size, Protection));
}

static void Enter(void) { assert(!Locked); SetPagedAccess(PROT_NONE); Locked = 1; }
static void Leave(void) { assert(Locked); Locked = 0; SetPagedAccess(PROT_READ | PROT_WRITE); }

static void OnFault(int Signal)
{
    static const char Text[] = "FAIL paged pool touched where it may not be resident\n";
    (void)!write(2, Text, sizeof(Text) - 1);
    _exit(1);
}

static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    assert(!Locked || Pool == NonPagedPool);
    for (size_t i = 0; i < 64; i++)
    {
        if (Blocks[i].Base)
            continue;
        Blocks[i].Size = (Size + PageSize) & ~(PageSize - 1);
        Blocks[i].Base = mmap(NULL, Blocks[i].Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        assert(Blocks[i].Base != MAP_FAILED);
        Blocks[i].Paged = Pool == PagedPool;
        return Blocks[i].Base;
    }
    abort();
}

static void ExFreePoolWithTag(void *Pointer, ULONG Tag)
{
    for (size_t i = 0; i < 64; i++)
        if (Blocks[i].Base == Pointer)
        {
            assert(!munmap(Blocks[i].Base, Blocks[i].Size));
            Blocks[i].Base = NULL;
            return;
        }
    abort();
}

#define ExAllocatePool(p, n) ExAllocatePoolWithTag((p), (n), 0)
#define ExAllocatePoolZero ExAllocatePoolWithTag
#define ExFreePool(p) ExFreePoolWithTag((p), 0)
static void KeAcquireSpinLock(PKSPIN_LOCK Lock, KIRQL *Irql) { *Irql = 0; Enter(); }
static void KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Irql) { Leave(); }

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

static void Setup(void)
{
    PageSize = (size_t)sysconf(_SC_PAGESIZE);
    assert(signal(SIGSEGV, OnFault) != SIG_ERR && signal(SIGBUS, OnFault) != SIG_ERR);
}
'''


def function(source, name):
    match = re.search(r'(?m)^(?:[A-Za-z_][\w \t*]*[ \t*])?' + re.escape(name) + r'\([^;{]*?\)\s*(?:/\*.*?\*/\s*)?\{',
                      source, re.S)
    if not match:
        raise RuntimeError(f'{name} not found')
    start = match.start()
    while True:
        previous = source.rfind('\n', 0, start - 1) + 1
        if not re.fullmatch(r'[A-Za-z_][\w *]*', source[previous:start].strip()):
            break
        start = previous
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


NDIS = r'''
#define NDIS_DbgPrint(...) ((void)0)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define NDIS_STATUS_RESOURCES ((NDIS_STATUS)0xC000009A)
#define NDIS_VERSION 0x50001
#define REG_DWORD 4
#define REG_SZ 1
#define REG_MULTI_SZ 7
#define REG_BINARY 3
enum { NdisEnvironmentWindowsNt = 2, NdisProcessorX86 = 0 };
enum { MINIPORT_RESOURCE_TYPE_REGISTRY_DATA, MINIPORT_RESOURCE_TYPE_MEMORY };
enum { KeyValuePartialInformation = 2 };
typedef enum { NdisParameterInteger, NdisParameterHexInteger, NdisParameterString, NdisParameterMultiString, NdisParameterBinary } NDIS_PARAMETER_TYPE;
typedef struct {
    NDIS_PARAMETER_TYPE ParameterType;
    union { ULONG IntegerData; NDIS_STRING StringData; struct { USHORT Length; PVOID Buffer; } BinaryData; } ParameterData;
} NDIS_CONFIGURATION_PARAMETER, *PNDIS_CONFIGURATION_PARAMETER;
typedef struct { LIST_ENTRY ListEntry; ULONG ResourceType; PVOID Resource; } MINIPORT_RESOURCE, *PMINIPORT_RESOURCE;
typedef struct { HANDLE Handle; KSPIN_LOCK ResourceLock; LIST_ENTRY ResourceListHead; BOOLEAN AdapterDefaults; } MINIPORT_CONFIGURATION_CONTEXT, *PMINIPORT_CONFIGURATION_CONTEXT;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION;
static int Same(const WCHAR *a, const WCHAR *b, size_t n) { while (n-- && *a) if (*a++ != *b++) return 1; return 0; }
static size_t Length16(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
#define wcsncmp Same
#define wcslen Length16
#define NdisInitUnicodeString(s, t) ((s)->Buffer = (t), (s)->Length = sizeof(t) - 2, (s)->MaximumLength = sizeof(t))
static void ZwClose(HANDLE h) { }
static NTSTATUS MiniportOpenAdapterDefaults(HANDLE *h) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static NTSTATUS RtlUnicodeStringToInteger(PUNICODE_STRING s, ULONG b, PULONG v) { return STATUS_INVALID_PARAMETER; }
static NTSTATUS RtlIntegerToUnicodeString(ULONG v, ULONG b, PUNICODE_STRING s) { abort(); }
static BOOLEAN IsValidNumericString(PNDIS_STRING s, ULONG b) { return FALSE; }
static UCHAR UnicodeToHexByte(WCHAR c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }
static const WCHAR Mac[] = L"02AABBCCDDEE";
static NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, int Class, PVOID Out, ULONG Size, PULONG Needed)
{
    KEY_VALUE_PARTIAL_INFORMATION *Info = Out;
    *Needed = offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(Mac);
    if (Size < *Needed) return STATUS_BUFFER_TOO_SMALL;
    Info->Type = REG_SZ;
    Info->DataLength = sizeof(Mac);
    memcpy(Info->Data, Mac, sizeof(Mac));
    return STATUS_SUCCESS;
}
static void ExInterlockedInsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry, PKSPIN_LOCK Lock)
{
    Enter();
    InsertTailList(Head, Entry);
    Leave();
}
'''


def ndis_configuration(read):
    source = read('drivers/network/ndis/ndis/config.c')
    return NDIS + function(source, 'NdisReadConfiguration') + function(source, 'NdisReadNetworkAddress') + r'''
int main(int Count, char **Arguments)
{
    static const WCHAR *const Names[] = {L"Environment", L"ProcessorType", L"NdisVersion"};
    MINIPORT_CONFIGURATION_CONTEXT Context = {0};
    PNDIS_CONFIGURATION_PARAMETER Parameter;
    UINT Which = atoi(Arguments[1]), Length;
    NDIS_STATUS Status;
    PVOID Address;

    Setup();
    InitializeListHead(&Context.ResourceListHead);
    if (Which < 3)
    {
        NDIS_STRING Keyword = {Length16(Names[Which]) * 2, Length16(Names[Which]) * 2, (PWSTR)Names[Which]};
        NdisReadConfiguration(&Status, &Parameter, &Context, &Keyword, NdisParameterInteger);
        assert(Status == NDIS_STATUS_SUCCESS && Parameter->ParameterType == NdisParameterInteger);
        assert(CONTAINING_RECORD(Context.ResourceListHead.Flink, MINIPORT_RESOURCE, ListEntry)->Resource == Parameter);
        return 0;
    }
    NdisReadNetworkAddress(&Status, &Address, &Length, &Context);
    assert(Status == NDIS_STATUS_SUCCESS && Length == 6 && !memcmp(Address, "\x02\xAA\xBB\xCC\xDD\xEE", 6));
    assert(CONTAINING_RECORD(Context.ResourceListHead.Blink, MINIPORT_RESOURCE, ListEntry)->Resource == Address);
    return 0;
}
'''


NEIGHBOR = r'''
#define TI_DbgPrint(...) ((void)0)
#define NB_HASHMASK 15
#define NUD_INCOMPLETE 1
#define NUD_PERMANENT 2
#define ARP_COMPLETE_TIMEOUT 1
#define ETYPE_IPv4 8
#define LAN_PROTO_ARP 2
#define ARP_OPCODE_REQUEST 0x100
#define ARP_OPCODE_REPLY 0x200
#define WN2H(x) ((USHORT)(((x) << 8) | ((x) >> 8)))
#define TcpipAcquireSpinLock KeAcquireSpinLock
#define TcpipReleaseSpinLock KeReleaseSpinLock
#define QUERY_CONTEXT_TAG 0
#define PACKET_BUFFER_TAG 0
typedef struct { USHORT HWType, ProtoType; UCHAR HWAddrLen, ProtoAddrLen; USHORT Opcode; } ARP_HEADER, *PARP_HEADER;
typedef struct { int Type; union { ULONG IPv4Address; } Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { void (*DLComplete)(void); } NDIS_PACKET, *PNDIS_PACKET;
#define PC(p) (p)
typedef struct { PUCHAR Address; UINT AddressLength; PVOID Context; void (*Transmit)(PVOID, PVOID, UINT, PVOID, USHORT); } IP_INTERFACE, *PIP_INTERFACE;
typedef struct _IP_PACKET { void (*Free)(struct _IP_PACKET *); PVOID Header; BOOLEAN MappedHeader; PNDIS_PACKET NdisPacket; UINT Position; } IP_PACKET, *PIP_PACKET;
typedef struct { BOOLEAN Removed; IP_ADDRESS Address; PVOID LinkAddress; UINT LinkAddressLength; UCHAR State; UINT EventTimer, EventCount; } NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;
static struct { KSPIN_LOCK Lock; } NeighborCache[NB_HASHMASK + 1];
static UCHAR Known[6];
static NEIGHBOR_CACHE_ENTRY Entry = {.LinkAddress = Known, .LinkAddressLength = 6};
static void NBSendPackets(PNEIGHBOR_CACHE_ENTRY NCE) { }
'''


def arp_receive(read):
    return NEIGHBOR + r'''
static const UCHAR Frame[] = {0, 1, 8, 0, 6, 4, 0, 2, 2, 1, 2, 3, 4, 5, 10, 0, 0, 2, 2, 9, 9, 9, 9, 9, 10, 0, 0, 1};
static UINT CopyPacketToBuffer(PCHAR To, PNDIS_PACKET Packet, UINT Offset, UINT Size)
{
    if (Offset + Size > sizeof(Frame)) return 0;
    memcpy(To, Frame + Offset, Size);
    return Size;
}
static int ForUs;
static void AddrInitIPv4(PIP_ADDRESS Address, ULONG Value) { Address->Address.IPv4Address = Value; }
static void NteDadConflict(PIP_INTERFACE i, ULONG s, ULONG t, PVOID l) { }
static BOOLEAN IsInterfaceAddress(PIP_INTERFACE i, PIP_ADDRESS a) { return ForUs; }
static PNEIGHBOR_CACHE_ENTRY NBLocateNeighbor(PIP_ADDRESS a, PIP_INTERFACE i) { return &Entry; }
static void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY NCE) { }
static PNEIGHBOR_CACHE_ENTRY NBAddNeighbor(PIP_INTERFACE i, PIP_ADDRESS a, PVOID l, UINT n, UCHAR s, UINT t) { abort(); }
static PNDIS_PACKET PrepareARPPacket(PIP_INTERFACE a, USHORT b, USHORT c, UCHAR d, UCHAR e, PVOID f, PVOID g, PVOID h, PVOID i, USHORT j) { abort(); }
static void ARPTransmitComplete(void) { }
static void PacketFree(PIP_PACKET Packet) { if (Packet->Header) ExFreePool(Packet->Header); }
''' + function(read('drivers/network/tcpip/ip/network/neighbor.c'), 'NBUpdateNeighbor') + \
        function(read('drivers/network/tcpip/ip/network/arp.c'), 'ARPReceive') + r'''
int main(int Count, char **Arguments)
{
    static UCHAR Own[6] = {2, 9, 9, 9, 9, 9};
    IP_INTERFACE Interface = {.Address = Own, .AddressLength = 6};
    IP_PACKET Packet = {.Free = PacketFree};

    Setup();
    ForUs = atoi(Arguments[1]);
    ARPReceive(&Interface, &Packet);
    assert(!memcmp(Known, Frame + 8, 6));
    return 0;
}
'''


def hardware_address_query(read):
    source = read('drivers/network/tcpip/tcpip/dispatch.c')
    allocation = re.search(r'PVOID LinkAddress = ExAllocatePoolWithTag\([^;]*;', source).group(0)
    update = re.search(r'memset\(LinkAddress, .*?ExFreePoolWithTag\(LinkAddress[^;]*;', source, re.S).group(0)
    return NEIGHBOR + function(read('drivers/network/tcpip/ip/network/neighbor.c'), 'NBUpdateNeighbor') + r'''
int main(void)
{
    PNEIGHBOR_CACHE_ENTRY NCE = &Entry;

    Setup();
    ''' + allocation + '\n    ' + update + r'''
    assert(Known[0] == 0xff && Known[5] == 0xff && Entry.State == NUD_INCOMPLETE);
    return 0;
}
'''


def display_string(read):
    return r'''
#define INBV_TAG 0
#define EXCEPTION_EXECUTE_HANDLER 1
#define ProbeForRead(a, b, c) ((void)0)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_INVALID_PARAMETER
#define SeTcbPrivilege 7
static int Mode;
static char Shown[8], Sent[8];
static KPROCESSOR_MODE ExGetPreviousMode(void) { return Mode; }
static BOOLEAN SeSinglePrivilegeCheck(int p, KPROCESSOR_MODE m) { return TRUE; }
static ULONG RtlxUnicodeStringToOemSize(PUNICODE_STRING s) { return s->Length / 2 + 1; }
static NTSTATUS RtlUnicodeStringToOemString(OEM_STRING *o, PUNICODE_STRING s, BOOLEAN a)
{
    assert(!Locked);
    for (o->Length = 0; o->Length < s->Length / 2; o->Length++) o->Buffer[o->Length] = (CHAR)s->Buffer[o->Length];
    o->Buffer[o->Length] = 0;
    return STATUS_SUCCESS;
}
static BOOLEAN InbvDisplayString(PCHAR s) { Enter(); strcpy(Shown, s); Leave(); return TRUE; }
enum { HeadlessCmdPutString = 4 };
static NTSTATUS HeadlessDispatch(int c, PVOID s, size_t n, PVOID o, PVOID m) { Enter(); assert(strlen(s) + 1 == n); strcpy(Sent, s); Leave(); return STATUS_SUCCESS; }
''' + function(read('ntos/inbv/display.c'), 'NtDisplayString') + r'''
int main(int Count, char **Arguments)
{
    UNICODE_STRING Text = {8, 8, L"boot"};

    Setup();
    Mode = atoi(Arguments[1]);
    assert(NtDisplayString(&Text) == STATUS_SUCCESS);
    assert(!strcmp(Shown, "boot") && !strcmp(Sent, "boot"));
    return 0;
}
'''


def resource_database(read):
    source = read('ntos/io/pnpmgr/pnpresdb.c')
    return r'''
enum { CmResourceTypePort = 1, CmResourceTypeInterrupt, CmResourceTypeMemory, CmResourceTypeDma, CmResourceTypeBusNumber = 6, CmResourceTypeMemoryLarge = 7 };
enum { CmResourceShareDeviceExclusive = 1, CmResourceShareShared = 3 };
enum { CM_RESOURCE_MEMORY_WINDOW_DECODE = 0x80, CM_RESOURCE_PORT_WINDOW_DECODE = 0x100, CM_RESOURCE_INTERRUPT_MESSAGE = 2 };
typedef union { UINT64 QuadPart; } LARGE;
typedef struct {
    UCHAR Type, ShareDisposition; USHORT Flags;
    union { struct { LARGE Start; ULONG Length; } Port, Memory; struct { ULONG Level, Vector; } Interrupt; struct { ULONG Start, Length; } BusNumber; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct DEVICE { int Unused; } *PDEVICE_OBJECT;
typedef struct NODE { struct NODE *Parent; PDEVICE_OBJECT PhysicalDeviceObject; UNICODE_STRING InstancePath; } *PDEVICE_NODE;
typedef enum { PiResClassMemory, PiResClassPort, PiResClassInterrupt, PiResClassDma, PiResClassBusNumber, PiResClassMax } PI_RES_CLASS;
typedef struct { LIST_ENTRY ListEntry; PDEVICE_NODE Owner; PVOID Claimant; CM_PARTIAL_RESOURCE_DESCRIPTOR Desc; } PI_RES_ENTRY, *PPI_RES_ENTRY;
static struct { LIST_ENTRY List; KSPIN_LOCK Lock; } IopResBuckets[PiResClassMax];
static UCHAR IopResDbHalReport, IopResDbBootClaim;
static BOOLEAN IopResDbReady = TRUE;
static UINT64 RtlCmDecodeMemIoResource(PCM_PARTIAL_RESOURCE_DESCRIPTOR d, UINT64 *s) { *s = d->u.Memory.Start.QuadPart; return d->u.Memory.Length; }
static UINT64 MmGetPhysicalAddressLimit(void) { return 1ull << 40; }
static BOOLEAN IopDmaDescriptorsConflict(PCM_PARTIAL_RESOURCE_DESCRIPTOR a, PCM_PARTIAL_RESOURCE_DESCRIPTOR b) { return FALSE; }
static BOOLEAN ObReferenceObjectSafe(PVOID p) { return TRUE; }
static void ObDereferenceObjectDeferDelete(PVOID p) { }
static PDEVICE_NODE IopGetDeviceNode(PDEVICE_OBJECT p) { return NULL; }
''' + ''.join(function(source, name) for name in ('IopResClassFromType', 'IopResDbIsAncestorOrSelf', 'IopResDbLast',
                                                  'IopResDbWindowHolds', 'IopResDbConflict', 'IopResDbCheck')) + r'''
int main(void)
{
    PI_RES_ENTRY Held = {.Claimant = &Held, .Desc = {CmResourceTypeMemory, CmResourceShareDeviceExclusive, 0, {.Memory = {{0x1000}, 0x1000}}}};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Other;

    Setup();
    InitializeListHead(&IopResBuckets[PiResClassMemory].List);
    InsertTailList(&IopResBuckets[PiResClassMemory].List, &Held.ListEntry);
    Candidate = ExAllocatePool(PagedPool, sizeof(*Candidate));
    *Candidate = Held.Desc;
    Candidate->u.Memory.Start.QuadPart = 0x1800;
    assert(IopResDbCheck(Candidate, NULL, NULL, FALSE, &Other) && Other.u.Memory.Start.QuadPart == 0x1000);
    Candidate->u.Memory.Start.QuadPart = 0x2000;
    assert(!IopResDbCheck(Candidate, NULL, NULL, FALSE, NULL));
    return 0;
}
'''


CASES = {'ndis_environment': (ndis_configuration, 0), 'ndis_processor_type': (ndis_configuration, 1),
         'ndis_version': (ndis_configuration, 2), 'ndis_network_address': (ndis_configuration, 3),
         'arp_for_another_host': (arp_receive, 0), 'arp_for_this_host': (arp_receive, 1),
         'hardware_address_query': (hardware_address_query, 0), 'display_string_kernel': (display_string, 0),
         'display_string_user': (display_string, 1), 'resource_database': (resource_database, 0)}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
build, argument = CASES[options.case]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + build(lambda name: (options.root / name).read_text(errors='replace').replace('\r\n', '\n')))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary), str(argument)]).returncode else 0)
