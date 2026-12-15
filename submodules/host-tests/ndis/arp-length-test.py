# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that ARP packets are taken only with the address lengths of the link
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TRUE 1
#define FALSE 0
#define PAGED_CODE()
#define TI_DbgPrint(...) ((void)0)
#define PagedPool 1
#define NonPagedPool 0
#define PACKET_BUFFER_TAG 0
#define NUD_PERMANENT 2
#define ARP_COMPLETE_TIMEOUT 1
#define ETYPE_IPv4 8
#define LAN_PROTO_ARP 2
#define ARP_OPCODE_REQUEST 0x100
#define ARP_OPCODE_REPLY 0x200
#define WN2H(x) ((USHORT)(((x) << 8) | ((x) >> 8)))
#define PC(p) (p)
typedef void VOID, *PVOID;
typedef char *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int UINT, ULONG, *PULONG, IPv4_RAW_ADDRESS;
typedef struct { USHORT HWType, ProtoType; UCHAR HWAddrLen, ProtoAddrLen; USHORT Opcode; } ARP_HEADER, *PARP_HEADER;
typedef struct { union { ULONG IPv4Address; } Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { void *DLComplete; } NDIS_PACKET, *PNDIS_PACKET;
typedef struct { PUCHAR Address; UINT AddressLength; PVOID Context; void (*Transmit)(PVOID, PVOID, UINT, PVOID, USHORT); } IP_INTERFACE, *PIP_INTERFACE;
typedef struct _IP_PACKET { void (*Free)(struct _IP_PACKET *); PVOID Header; BOOLEAN MappedHeader; PNDIS_PACKET NdisPacket; UINT Position; } IP_PACKET, *PIP_PACKET;
typedef struct { UCHAR State; } NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;
static UCHAR Frame[8 + 2 * 255 + 2 * 255];
static UINT Learned, Replies, Freed;
static NDIS_PACKET Reply;
static PVOID ExAllocatePool(int Pool, size_t Size) { return malloc(Size ? Size : 1); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag) { return malloc(Size); }
static void ExFreePool(PVOID p) { free(p); }
static UINT CopyPacketToBuffer(PCHAR To, PNDIS_PACKET Packet, UINT Offset, UINT Size) { memcpy(To, Frame + Offset, Size); return Size; }
static void AddrInitIPv4(PIP_ADDRESS Address, ULONG Value) { Address->Address.IPv4Address = Value; }
static void NteDadConflict(PIP_INTERFACE i, ULONG s, ULONG t, PVOID l) { }
static BOOLEAN IsInterfaceAddress(PIP_INTERFACE i, PIP_ADDRESS a) { return TRUE; }
static PNEIGHBOR_CACHE_ENTRY NBLocateNeighbor(PIP_ADDRESS a, PIP_INTERFACE i) { return NULL; }
static void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY n) { }
static void NBUpdateNeighbor(PNEIGHBOR_CACHE_ENTRY n, PVOID l, UCHAR s) { }
static PNEIGHBOR_CACHE_ENTRY NBAddNeighbor(PIP_INTERFACE i, PIP_ADDRESS a, PVOID l, UINT n, UCHAR s, UINT t) { Learned = n; return NULL; }
static PNDIS_PACKET PrepareARPPacket(PIP_INTERFACE a, USHORT b, USHORT c, UCHAR d, UCHAR e, PVOID f, PVOID g, PVOID h, PVOID i, USHORT j) { return &Reply; }
static void ARPTransmitComplete(void) { }
static void Transmit(PVOID c, PVOID p, UINT o, PVOID l, USHORT t) { Replies++; }
static void PacketFree(PIP_PACKET Packet) { free(Packet->Header); Freed++; }
'''

MAIN = r'''
int main(int Count, char **Arguments)
{
    static UCHAR Own[6] = {2, 9, 9, 9, 9, 9};
    IP_INTERFACE Interface = {Own, 6, NULL, Transmit};
    IP_PACKET Packet = {.Free = PacketFree};
    UINT Hardware = atoi(Arguments[1]), Protocol = atoi(Arguments[2]), Good = Hardware == 6 && Protocol == 4;
    static const UCHAR Start[] = {0, 1, 8, 0, 0, 0, 0, 1};

    memcpy(Frame, Start, sizeof(Start));
    Frame[4] = Hardware;
    Frame[5] = Protocol;
    ARPReceive(&Interface, &Packet);
    assert(Freed == 1);
    if (Good)
        return Learned != 6 || Replies != 1;
    if (Learned || Replies)
        printf("FAIL an ARP packet with address lengths %u and %u was used\n", Hardware, Protocol);
    return Learned || Replies;
}
'''

CASES = {'ethernet': (6, 4), 'short_hardware': (1, 4), 'long_hardware': (255, 4), 'no_hardware': (0, 4),
         'short_protocol': (6, 1), 'long_protocol': (6, 255), 'both_short': (1, 1)}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
source = (options.root / 'drivers/network/tcpip/ip/network/arp.c').read_text(errors='replace').replace('\r\n', '\n')
receive = re.search(r'^VOID ARPReceive\(.*?^\}\n', source, re.M | re.S).group(0)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + receive + MAIN)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fsanitize=address', '-g',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary), *map(str, CASES[options.case])]).returncode else 0)
