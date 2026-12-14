# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check what the caller of IcmpSendEcho learns about the IPv4 header of a reply
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define NTAPI
#define VOID void
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _In_reads_bytes_(n)
#define _In_reads_bytes_opt_(n)
#define TI_DbgPrint(...) ((void)0)
#define STATUS_SUCCESS 0
#define UINT16_MAX 65535
#define IPPROTO_ICMP 1
#define NonPagedPool 0
#define OUT_DATA_TAG 0
#define DelayedWorkQueue 0
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlCopyMemory memcpy
typedef void *PVOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, UINT8;
typedef unsigned short USHORT, UINT16;
typedef unsigned int ULONG, UINT32, IPv4_RAW_ADDRESS, KIRQL;
typedef int LONG, NTSTATUS, KSPIN_LOCK, KTIMER;
typedef long long INT64;
typedef union { INT64 QuadPart; } LARGE_INTEGER;
typedef struct { union { PVOID SystemBuffer; } AssociatedIrp; PVOID UserBuffer; } IRP, *PIRP;
'''

MIDDLE = r'''
typedef struct { USHORT Identifier, Sequence; IPAddr DestinationAddress; BOOLEAN SendFailed; KSPIN_LOCK ReplyLock; LARGE_INTEGER TimerResolution; INT64 StartTicks; PIRP Irp; PUCHAR CurrentReply; UINT32 RemainingSize; LONG nReplies; PVOID FinishWorker; KTIMER TimeoutTimer; } ICMP_PACKET_CONTEXT, *PICMP_PACKET_CONTEXT;
static int Finished;
static LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *Frequency) { LARGE_INTEGER Now = {1000}; return Now; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Irql) { if ((*Lock)++) _exit(3); }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Irql) { if (--*Lock) _exit(3); }
static BOOLEAN KeCancelTimer(KTIMER *Timer) { BOOLEAN Was = *Timer; *Timer = 0; return Was; }
static void EndRequestHandler(void) { }
static void IoQueueWorkItem(PVOID Item, void *Routine, int Queue, PVOID Context) { Finished++; }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag) { return malloc(Size); }
static void ExFreePoolWithTag(PVOID p, ULONG Tag) { free(p); }
'''

# What the routines that put a datagram together ask for
REASSEMBLY = r'''
#include <assert.h>
#include <stddef.h>
#define ASSERT assert
#define PAGED_CODE()
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define DISPLAY_IP_PACKET(x) ((void)0)
#define IP_ADDRESS_V4 4
#define MAXUINT 0xffffffffu
#define ANYSIZE_ARRAY 1
#define PACKET_BUFFER_TAG 0
#define DATAGRAM_FRAGMENT_TAG 0
#define FIELD_OFFSET offsetof
#define max(a, b) ((a) > (b) ? (a) : (b))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define InterlockedIncrement(p) __sync_add_and_fetch(p, 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p, 1)
#define InterlockedExchangeAdd64(p, n) __sync_fetch_and_add(p, n)
#define InterlockedCompareExchange64(p, n, o) __sync_val_compare_and_swap(p, o, n)
#define TcpipInitializeSpinLock(l) (*(l) = 0)
#define TcpipAcquireSpinLock(l, i) ((void)(i), Take(l))
#define TcpipReleaseSpinLock(l, i) ((void)(i), Give(l))
#define TcpipAcquireSpinLockAtDpcLevel Take
#define TcpipReleaseSpinLockFromDpcLevel Give
#define ExFreeToNPagedLookasideList(l, p) free(p)
#define AddrInitIPv4(a, v) ((a)->Type = IP_ADDRESS_V4, (a)->Address.IPv4Address = (v))
#define AddrIsEqual(a, b) ((a)->Address.IPv4Address == (b)->Address.IPv4Address)
typedef unsigned int UINT, NDIS_STATUS;
typedef int *PKSPIN_LOCK;
typedef KIRQL *PKIRQL;
typedef char *PCHAR;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef long long LONG64;
typedef unsigned long long ULONGLONG;
typedef struct LIST_ENTRY { struct LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef USHORT IPv6_RAW_ADDRESS[8];
typedef int WFP_SHIM_TAG, IP_INTERFACE, *PIP_INTERFACE;
typedef void *PNDIS_PACKET, *PIP_HEADER;
typedef void (*OBJECT_FREE_ROUTINE)(PVOID Object);
static size_t IPDRList, IPHoleList;
static USHORT IPv4Checksum(const void *Data, UINT Size, ULONG Sum) { const USHORT *w = Data; for (; Size; Size -= 2) Sum += *w++; while (Sum >> 16) Sum = (Sum & 0xffff) + (Sum >> 16); return ~Sum; }
static void Take(KSPIN_LOCK *Lock) { if ((*Lock)++) _exit(3); }
static void Give(KSPIN_LOCK *Lock) { if (--*Lock) _exit(3); }
static PVOID ExAllocateFromNPagedLookasideList(size_t *List) { return malloc(*List); }
static void InitializeListHead(PLIST_ENTRY l) { l->Flink = l->Blink = l; }
static BOOLEAN IsListEmpty(PLIST_ENTRY l) { return l->Flink == l; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY l) { PLIST_ENTRY e = l->Flink; RemoveEntryList(e); return e; }
static void InsertTailList(PLIST_ENTRY l, PLIST_ENTRY e) { e->Flink = l; e->Blink = l->Blink; l->Blink->Flink = e; l->Blink = e; }
static UINT CopyPacketToBuffer(PCHAR To, PNDIS_PACKET From, UINT Offset, UINT Size) { memcpy(To, (PCHAR)From + Offset, Size); return Size; }
'''

RECEIVED = r'''
static ICMP_PACKET_CONTEXT Context;
static LIST_ENTRY ReassemblyListHead = {&ReassemblyListHead, &ReassemblyListHead};
static KSPIN_LOCK ReassemblyListLock;
static ULONGLONG ReassemblyLimit = 1 << 20;
static volatile LONG64 ReassemblyBytes;
static BOOLEAN ForUs = TRUE;
static int Forwarded = -1, ValidHeader;
static void FreeDatagram(PVOID Packet) { free(((PIP_PACKET)Packet)->Header); }
static void IPInitializePacket(PIP_PACKET Packet, ULONG Type) { memset(Packet, 0, sizeof(*Packet)); Packet->Type = Type; Packet->Free = FreeDatagram; }
static BOOLEAN IPv4AcceptDestination(PIP_INTERFACE IF, IP_ADDRESS *Address, BOOLEAN *Forward) { *Forward = !ForUs; return ForUs; }
static void IPv4Forward(PIP_INTERFACE IF, PIP_PACKET Packet) { Forwarded = WN2H(((PIPv4_HEADER)Packet->Header)->FlagsFragOfs); }
static void IPDispatchProtocol(PIP_INTERFACE IF, PIP_PACKET Packet)
{
    ULONG Taken, Address = Packet->SrcAddr.Address.IPv4Address;
    PIPv4_HEADER Header = Packet->Header;
    ValidHeader = WN2H(Header->TotalLength) == Packet->TotalSize && !IPv4Checksum(Header, Packet->HeaderSize, 0);
    ReceiveDatagram(&Context, 4, &Address, 0, NULL, 0, Packet->TotalSize, Packet->TotalSize, &Taken, Packet->Header, NULL);
}
'''

MAIN = r'''
/* The caller asks host 1 and has a buffer of its own, the driver works in the system buffer */
static union { unsigned long long Align; UCHAR Bytes[512]; } System, User;
static IRP Irp = {{&System}, &User};
static ICMP_PACKET_CONTEXT Context;
static ULONG BufferSize = sizeof(User);
static const UCHAR RecordRoute[8] = {7, 7, 4, 10, 0, 0, 9, 0};

static void Start(void)
{
    Context.Identifier = 0x1234; Context.Sequence = 0x5678; Context.DestinationAddress = 0x0100000a;
    Context.TimerResolution.QuadPart = 1000; Context.Irp = &Irp; Context.CurrentReply = System.Bytes;
    Context.RemainingSize = BufferSize; Context.TimeoutTimer = 1;
}
/* A datagram as it is on the wire: the flags and the offset are two bytes, the high one first */
static void Receive(UCHAR Type, USHORT FlagsFragOfs, UCHAR Ttl, UCHAR Tos, const UCHAR *Options, ULONG OptionsSize, const char *Data)
{
    _Alignas(8) UCHAR Packet[256] = {0};
    ULONG Size = 20 + OptionsSize, Taken, Address = 0x0100000a;
    ICMP_HEADER Echo = {Type, 0, 0, Context.Identifier, Context.Sequence};
    Packet[0] = 0x40 | Size / 4; Packet[1] = Tos; Packet[6] = FlagsFragOfs >> 8; Packet[7] = (UCHAR)FlagsFragOfs; Packet[8] = Ttl; Packet[9] = IPPROTO_ICMP;
    memcpy(Packet + 12, &Address, 4);
    if (OptionsSize) memcpy(Packet + 20, Options, OptionsSize);
    memcpy(Packet + Size, &Echo, 8); Size += 8;
    if (Type != ICMP_TYPE_ECHO_REPLY)
    {
        /* An error quotes the request, which had other values in its header */
        Echo.Type = ICMP_TYPE_ECHO_REQUEST;
        Packet[Size] = 0x45; Packet[Size + 1] = 0x77; Packet[Size + 6] = 0x40; Packet[Size + 8] = 1; Packet[Size + 9] = IPPROTO_ICMP;
        memcpy(Packet + Size + 16, &Address, 4); memcpy(Packet + Size + 20, &Echo, 8); Size += 28;
    }
    memcpy(Packet + Size, Data, strlen(Data)); Size += strlen(Data);
    ReceiveDatagram(&Context, 4, &Address, OptionsSize, OptionsSize ? Packet + 20 : NULL, 0, Size, Size, &Taken, Packet, NULL);
}
/* What EndRequestHandler and the I/O manager do */
static PICMP_ECHO_REPLY End(void) { memcpy(&User, &System, IcmpPackReplies(&Irp, Context.nReplies, BufferSize)); return (PICMP_ECHO_REPLY)&User; }
static int Flags(USHORT FlagsFragOfs) { Start(); Receive(ICMP_TYPE_ECHO_REPLY, FlagsFragOfs, 64, 0, NULL, 0, "data"); if (Context.nReplies != 1 || Finished != 1) return -1; return End()->Options.Flags; }

static int NoFlag(void) { return Flags(0) == 0; }
static int DontFragment(void) { return Flags(0x4000) == IP_FLAG_DF; }
/* A datagram that came in pieces can still have the flag of its first one */
static int MoreFragments(void) { return Flags(0x2000) == 0; }
static int BothFlags(void) { return Flags(0x6000) == IP_FLAG_DF; }
static int ReservedFlag(void) { return Flags(0x8000) == 0; }
static int OffsetIsNoFlag(void) { return Flags(0x00e0) == 0; }
static int OffsetAndFlag(void) { return Flags(0x5fff) == IP_FLAG_DF; }
static int TtlAndTos(void) { PICMP_ECHO_REPLY r; Start(); Receive(ICMP_TYPE_ECHO_REPLY, 0x4000, 0xfe, 0xb8, NULL, 0, "data"); r = End(); return r->Options.Ttl == 0xfe && r->Options.Tos == 0xb8 && r->Options.OptionsSize == 0 && !r->Options.OptionsData && r->Address == 0x0100000a && r->Status == IP_SUCCESS; }
static int WithOptions(void)
{
    PICMP_ECHO_REPLY r;
    Start(); Receive(ICMP_TYPE_ECHO_REPLY, 0x4000, 63, 1, RecordRoute, 8, "data"); r = End();
    return r->Options.Flags == IP_FLAG_DF && r->Options.Ttl == 63 && r->Options.Tos == 1 && r->DataSize == 4 && r->Options.OptionsSize == 8 &&
           (PUCHAR)r->Data >= User.Bytes && (PUCHAR)r->Data + 4 <= User.Bytes + BufferSize && !memcmp(r->Data, "data", 4) &&
           r->Options.OptionsData >= User.Bytes && r->Options.OptionsData + 8 <= User.Bytes + BufferSize && !memcmp(r->Options.OptionsData, RecordRoute, 8);
}
static int NoRoomForOptions(void) { PICMP_ECHO_REPLY r; BufferSize = sizeof(ICMP_ECHO_REPLY) + 4; Start(); Receive(ICMP_TYPE_ECHO_REPLY, 0x4000, 63, 0, RecordRoute, 8, "data"); r = End(); return r->Options.Flags == IP_FLAG_DF && r->DataSize == 4 && !memcmp(r->Data, "data", 4) && !r->Options.OptionsSize && !r->Options.OptionsData; }
static int TwoReplies(void) { PICMP_ECHO_REPLY r; Start(); Receive(ICMP_TYPE_ECHO_REPLY, 0, 64, 2, NULL, 0, "one"); Receive(ICMP_TYPE_ECHO_REPLY, 0x4000, 128, 4, NULL, 0, "two"); r = End(); return Context.nReplies == 2 && Finished == 1 && !r[0].Options.Flags && r[0].Options.Ttl == 64 && r[0].Options.Tos == 2 && !memcmp(r[0].Data, "one", 3) && r[1].Options.Flags == IP_FLAG_DF && r[1].Options.Ttl == 128 && r[1].Options.Tos == 4 && !memcmp(r[1].Data, "two", 3); }
/* The header of the error itself counts, not the one that it quotes */
static int Expired(void) { PICMP_ECHO_REPLY r; Start(); Receive(ICMP_TYPE_TIME_EXCEEDED, 0, 250, 0xc0, NULL, 0, ""); r = End(); return r->Status == IP_TTL_EXPIRED_TRANSIT && !r->Options.Flags && r->Options.Ttl == 250 && r->Options.Tos == 0xc0; }
static int ExpiredDontFragment(void) { Start(); Receive(ICMP_TYPE_TIME_EXCEEDED, 0x4000, 250, 0, NULL, 0, ""); return End()->Options.Flags == IP_FLAG_DF; }
/* A reply in two fragments, as the second half of the driver's receive path gets them */
static void Fragment(USHORT FlagsFragOfs, const void *Data, ULONG Size)
{
    _Alignas(8) UCHAR Bytes[64] = {0x45};
    IP_PACKET Packet = {0};
    IP_INTERFACE Interface = 0;
    ULONG Address = 0x0100000a;
    Bytes[6] = FlagsFragOfs >> 8; Bytes[7] = (UCHAR)FlagsFragOfs; Bytes[8] = 64; Bytes[9] = IPPROTO_ICMP;
    memcpy(Bytes + 12, &Address, 4);
    memcpy(Bytes + 20, Data, Size);
    Packet.Header = Packet.NdisPacket = Bytes; Packet.HeaderSize = 20; Packet.TotalSize = 20 + Size;
    AddrInitIPv4(&Packet.SrcAddr, Address);
    ProcessFragment(&Interface, &Packet);
}
static void TwoFragments(USHORT Flags, BOOLEAN LastFirst)
{
    struct { ICMP_HEADER Echo; char Data[12]; } Reply = {{ICMP_TYPE_ECHO_REPLY, 0, 0, 0x1234, 0x5678}, "in two parts"};
    IPDRList = sizeof(IPDATAGRAM_REASSEMBLY); IPHoleList = sizeof(IPDATAGRAM_HOLE);
    Start();
    if (LastFirst) Fragment(Flags | 2, (PUCHAR)&Reply + 16, 4);
    Fragment(Flags | 0x2000, &Reply, 16);
    if (!LastFirst) Fragment(Flags | 2, (PUCHAR)&Reply + 16, 4);
}
static int InFragments(USHORT Flags, BOOLEAN LastFirst)
{
    PICMP_ECHO_REPLY r;
    TwoFragments(Flags, LastFirst); r = End();
    return Context.nReplies == 1 && Finished == 1 && r->DataSize == 12 && !memcmp(r->Data, "in two parts", 12) && r->Options.Ttl == 64 && !r->Options.Flags && ValidHeader && !ReassemblyBytes;
}
static int Fragments(void) { return InFragments(0, FALSE); }
static int FragmentsDontFragment(void) { return InFragments(0x4000, FALSE); }
static int FragmentsLastFirst(void) { return InFragments(0x4000, TRUE); }
/* A datagram for another host keeps the flag of its sender */
static int FragmentsForwarded(void) { ForUs = FALSE; TwoFragments(0x4000, FALSE); return !Context.nReplies && Forwarded >= 0 && (Forwarded & 0x4000); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Cases++;
    if (!WaitForCase(Child)) return;
    Failures++;
    printf("FAIL %s\n", What);
}
int main(void)
{
    Case("no flag", NoFlag);
    Case("don't fragment", DontFragment);
    Case("more fragments", MoreFragments);
    Case("don't fragment and more fragments", BothFlags);
    Case("the reserved flag", ReservedFlag);
    Case("a fragment offset is no flag", OffsetIsNoFlag);
    Case("don't fragment next to a fragment offset", OffsetAndFlag);
    Case("time to live and type of service", TtlAndTos);
    Case("with IP options", WithOptions);
    Case("no room for the IP options", NoRoomForOptions);
    Case("two replies with different headers", TwoReplies);
    Case("the time to live ran out", Expired);
    Case("the time to live ran out, don't fragment", ExpiredDontFragment);
    Case("in fragments", Fragments);
    Case("in fragments with don't fragment", FragmentsDontFragment);
    Case("in fragments with don't fragment, the last one first", FragmentsLastFirst);
    Case("in fragments with don't fragment for another host", FragmentsForwarded);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(path):
    return (options.root / path).read_text(errors='replace').replace('\r\n', '\n')


def part(source, pattern):
    return re.search(pattern, source, re.S | re.M).group(0)


def function(name):
    return part(source, r'^static\n[A-Z0-9 ]+\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n|^static [A-Z0-9]+\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n|^NTSTATUS\nNTAPI\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n')


driver = 'drivers/network/tcpip/'
source, ip, icmp, tcpip, export = (read(p) for p in (driver + 'tcpip/icmp.c', driver + 'include/ip.h', driver + 'include/icmp.h', driver + 'include/tcpip.h', 'sdk/include/psdk/ipexport.h'))
receive, fragments = read(driver + 'ip/network/receive.c'), read(driver + 'include/receive.h')
code = [PREFIX, part(export, r'^typedef ULONG IPAddr;$'), part(export, r'^typedef struct ip_option_information\n.*?^\} IP_OPTION_INFORMATION.*?;$'),
        part(export, r'^typedef struct icmp_echo_reply\n.*?^\} ICMP_ECHO_REPLY.*?;$')]
code += re.findall(r'(?m)^#define (?:IP_[A-Z_]+|MAX_OPT_SIZE) .*$', export) + re.findall(r'(?m)^#define ICMP_(?:TYPE|CODE)_.*$', icmp) + re.findall(r'(?m)^#define IPv4_\w+_MASK .*$', ip)
code += [part(ip, r'^typedef struct IPv4_HEADER \{.*?^\} IPv4_HEADER.*?;$'), part(icmp, r'^typedef struct ICMP_HEADER \{.*?^\} ICMP_HEADER.*?;$'), part(tcpip, r'^#define WN2H\(w\) .*?[^\\]$'), part(tcpip, r'^#define WH2N\(w\) .*?[^\\]$')]
code += [MIDDLE] + [function(n) for n in ('GetReplyStatus', 'IcmpPackReplies', 'IcmpMatchesRequest', 'ReceiveDatagram')]
code += [REASSEMBLY, part(ip, r'^typedef struct IP_ADDRESS \{.*?^\} IP_ADDRESS.*?;$'), part(ip, r'^typedef struct _IP_PACKET \{.*?^\} IP_PACKET.*?;$'), part(fragments, r'^#define MAX_OUT_OF_ORDER_FRAGMENTS .*?$')]
code += [part(fragments, r'^typedef struct ' + n + r' \{.*?^\} ' + n + r'.*?;$') for n in ('IP_FRAGMENT', 'IPDATAGRAM_HOLE', 'IPDATAGRAM_REASSEMBLY')]
code += [RECEIVED, part(receive, r'^PIPDATAGRAM_HOLE CreateHoleDescriptor\(.*?^VOID ProcessFragment\(.*?^\}\n'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
