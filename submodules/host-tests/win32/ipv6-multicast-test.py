# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check IPv6 multicast interface selection from Winsock to UDP
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
wsh = (args.root / 'dll/win32/wshtcpip/wshtcpip.c').read_text()
tcp = args.root / 'drivers/network/tcpip'
addr = (tcp / 'tcpip/ainfo.c').read_text()
udp = (tcp / 'ip/lwip_glue/ip.c').read_text()


def section(text, first, last):
    start = text.index(first)
    return text[start:text.index(last, start)]


getter = section(wsh[wsh.index('WSHGetSocketInformation('):], '    PSOCKET_CONTEXT Context', '    if (Level == IPPROTO_IP && OptionName == IP_UNICAST_IF)')
setter = wsh[wsh.index('WSHSetSocketInformation('):]
validate = section(setter, '        case IPPROTO_IPV6:', '            if (OptionName == IPV6_DONTFRAG)')
mapping = section(wsh, '       case IPPROTO_IPV6:', '             case IPV6_ADD_MEMBERSHIP:')
queued = section(setter[setter.index('Queued = Context->RequestQueue;'):], '        if (Level == IPPROTO_IP && OptionName == IP_MULTICAST_IF)', '        if (Level == IPPROTO_IP && OptionName == IP_MULTICAST_TTL)')
bound = section(setter, '    if (!Status && Level == IPPROTO_IP && OptionName == IP_MULTICAST_IF)', '    if (!Status && Level == IPPROTO_IP && OptionName == IP_MULTICAST_TTL)')
option = section(addr, '      case AO_OPTION_MCASTIF:', '      case AO_OPTION_IP_UCASTIF:')
route = section(udp, '    if (Control->PktInfo)', '    if (Control->DontFragmentSet')
dispatch = section(udp, '    if (Netif && !Control->PktInfo)', '    pcb->ttl = Ttl;')
fixture = r"""
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t ULONG;
typedef int INT;
typedef char *PCHAR;
typedef struct ctx { ULONG MulticastInterface, MulticastInterface6, MulticastTTL, MulticastLoop; INT AddressFamily, SocketType; } *PSOCKET_CONTEXT;
enum { IPPROTO_IP=1, IPPROTO_IPV6, IP_MULTICAST_IF, IP_MULTICAST_TTL, IP_MULTICAST_LOOP,
       IPV6_MULTICAST_IF, AF_INET6, SOCK_DGRAM, SOCK_STREAM, SOCK_RAW, AO_OPTION_MCASTIF,
       AO_OPTION_INDEX_MCASTIF, INFO_TYPE_ADDRESS_OBJECT, TDI_ADDRESS_TYPE_IP6, IP_ADDRESS_V6,
       NO_ERROR=0, TDI_SUCCESS=0, WSAEFAULT=-1, WSAENOPROTOOPT=-2, TDI_INVALID_PARAMETER=-3,
       WSAEADDRNOTAVAIL=-4, WSAEINVAL=-5, WSAEAFNOSUPPORT=-6 };
static int errors, refs, locks;
#define CHECK(e) do { if (!(e)) { printf("FAIL %d %s\n",__LINE__,#e); ++errors; } } while(0)
#define ASSERT CHECK
#define RtlCopyMemory memcpy
#define LockObject(a) (++locks)
#define UnlockObject(a) (--locks)
typedef struct iface {ULONG Index;} *PIP_INTERFACE;
static struct iface iface={7};
#define GetMulticastInterface(i) NULL
#define IPLocateInterfaceByIndex(i) ((i)==7 ? (++refs,&iface) : NULL)
#define IPDereferenceInterface(i) (--refs)
#define ValidateMulticastIndex(i) ((i)==7 || !(i) ? 0 : WSAEADDRNOTAVAIL)
struct addr { ULONG Family, MulticastInterface, MulticastInterface6; };
static int get(PSOCKET_CONTEXT HelperDllSocketContext, int Level, int OptionName, char *OptionValue, int *OptionLength) {
@GET@
    return WSAENOPROTOOPT;
}
static void map(int Level,int OptionName,ULONG *TdiType,ULONG *TdiId) {
    switch(Level) {
@MAP@
        default: break;
        }
    }
}
static int apply(struct addr *AddrFile, ULONG id, void *Buffer, unsigned BufferSize) {
    switch(id) {
@OPTION@
    }
    return TDI_INVALID_PARAMETER;
}
static int set(PSOCKET_CONTEXT Context, struct addr *a, int prebind, char *OptionValue, int OptionLength) {
    int Level=IPPROTO_IPV6, OptionName=IPV6_MULTICAST_IF, Status;
    ULONG InterfaceIndex=0, type=0,id=0;
    switch (Level) {
@VALIDATE@
        return 0;
    }
    map(Level,OptionName,&type,&id);
    CHECK(type==INFO_TYPE_ADDRESS_OBJECT && id==AO_OPTION_INDEX_MCASTIF);
    if (prebind) {
@QUEUED@
        return 0;
    }
    Status=apply(a,id,OptionValue,OptionLength);
@BOUND@
    return Status;
}
#define LibIPAddressToLwip(p,q) (*(q)=(p)->Type)
#define ip_2_ip6(p) (p)
#define ip6_addr_ismulticast(p) (*(p)==1)
#define NT_SUCCESS(s) ((s)>=0)
#define LibIP6RoutePktInfo(s,i,d,n) (chosen=(i),*(n)=&iface,0)
struct ctl { int PktInfo; struct {int Type;} Source; ULONG InterfaceIndex; };
struct msg { ULONG MulticastInterface6; int Destination, Status, Error; };
static int chosen;
#define udp_sendto_if(p,b,d,t,n) 1
#define udp_sendto_if_src(p,b,d,t,n,s) 2
#define udp_sendto(p,b,d,t) 3
static void send_packet(struct ctl *Control, struct msg *Send) {
    int Source=0; void *Netif=NULL;
@ROUTE@
@DISPATCH@
}
static int route(struct ctl *c, struct msg *m) {
    chosen=0; send_packet(c,m); return chosen;
}
int main(void) {
    struct addr a={.Family=TDI_ADDRESS_TYPE_IP6};
    struct ctx data={.AddressFamily=AF_INET6,.SocketType=SOCK_DGRAM,.MulticastInterface=99};
    PSOCKET_CONTEXT c=(void *)&data;
    ULONG value=7, out=42;
    int size=8;
#define GET() get(c,IPPROTO_IPV6,IPV6_MULTICAST_IF,(char *)&out,&size)
    CHECK(!GET() && out==0 && size==4);
    size=3; out=42;
    CHECK(GET()==WSAEFAULT && out==42);
    size=-1;
    CHECK(GET()==WSAEFAULT && out==42);
    size=4;
    CHECK(set(c,&a,1,(char *)&value,3)==WSAEFAULT);
    CHECK(!set(c,&a,1,(char *)&value,4) && !GET() && out==7);
    CHECK(!set(c,&a,0,(char *)&value,4) && a.MulticastInterface6==7 && c->MulticastInterface==99);
    value=8;
    CHECK(set(c,&a,1,(char *)&value,4)!=0 && !GET() && out==7);
    CHECK(apply(&a,AO_OPTION_INDEX_MCASTIF,&value,4)!=0 && a.MulticastInterface6==7);
    CHECK(!refs && !locks);
    struct ctl ctrl={0};
    struct msg m={.MulticastInterface6=a.MulticastInterface6,.Destination=1};
    CHECK(route(&ctrl,&m)==7 && m.Error==1);
    m.Destination=0;
    CHECK(!route(&ctrl,&m) && m.Error==3);
    m.Destination=1;
    ctrl.PktInfo=1; ctrl.Source.Type=IP_ADDRESS_V6; ctrl.InterfaceIndex=9;
    CHECK(route(&ctrl,&m)==9 && m.Error==2);
    value=0;
    CHECK(!set(c,&a,0,(char *)&value,4) && !GET() && !out && !a.MulticastInterface6);
    c->SocketType=SOCK_STREAM;
    CHECK(GET()==WSAENOPROTOOPT);
    return errors!=0;
}
"""
for key, body in (('GET', getter), ('VALIDATE', validate), ('MAP', mapping), ('OPTION', option),
                  ('QUEUED', queued), ('BOUND', bound), ('ROUTE', route), ('DISPATCH', dispatch)):
    fixture = fixture.replace('@' + key + '@', body)
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'ipv6'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
