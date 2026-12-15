# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that tcpip registers and updates an lwIP interface under the lwIP core lock
# COPYRIGHT:   Copyright 2026 LiberNT
#
# A stand-in for the lwIP tcpip thread holds the core lock for 100 ms and reads the netif list, the
# interface flags and the default interface, as its timers and input do. Meanwhile the adapter side
# registers an interface, or updates its link state or its IP information. The netif functions are
# stand-ins with the effect of the lwIP ones; netif_add runs the interface's init function, as lwIP does.
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define VOID void
#define ERR_OK 0
#define ETH_HWADDR_LEN 6
#define NETIF_FLAG_UP 0x01
#define NETIF_FLAG_BROADCAST 0x02
#define NETIF_FLAG_LINK_UP 0x04
#define NETIF_FLAG_MLD6 0x40
#define NETIF_ADD_MAC_FILTER 1
#define IP6_ADDR_TENTATIVE 0x08
#define IP6_ADDR_PREFERRED 0x30
#define MIB_IF_OPER_STATUS_OPERATIONAL 5
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
typedef unsigned int ULONG, *PULONG, u32_t;
typedef unsigned char UCHAR, u8_t;
typedef signed char s8_t, err_t;
typedef void *PVOID;
typedef struct { u32_t addr; } ip4_addr_t;
typedef struct { u32_t addr[4]; u8_t zone; } ip6_addr_t;
struct pbuf;
struct netif;
typedef err_t (*netif_init_fn)(struct netif *);
typedef err_t (*netif_input_fn)(struct pbuf *, struct netif *);
struct netif
{
    struct netif *next;
    ip4_addr_t ip_addr;
    void *state;
    u8_t hwaddr_len, hwaddr[6], flags, ip6_autoconfig_enabled;
    char name[2];
    unsigned short mtu;
    void *output, *output_ip6, *linkoutput, *mld_mac_filter;
};
typedef struct _IP_INTERFACE
{
    struct netif *TCPContext;
    ULONG AddressLength;
    UCHAR *Address;
    ULONG MTU;
    PVOID Context;
} IP_INTERFACE, *PIP_INTERFACE;
#define netif_ip4_addr(n) ((const ip4_addr_t *)&(n)->ip_addr)
#define ip4_addr_isany_val(a) ((a).addr == 0)
#define ip6_addr_set_allnodes_linklocal(a) ((a)->addr[0] = 0xFF02)
#define ip6_addr_set_loopback(a) ((a)->addr[3] = 1)

static struct netif *netif_list, *netif_default;
static pthread_mutex_t CoreLock;
static int Recursive;

static void LibTCPLockCore(void) { if (pthread_mutex_lock(&CoreLock) == EDEADLK) Recursive = 1; }
static void LibTCPUnlockCore(void) { pthread_mutex_unlock(&CoreLock); }
#define LOCK_TCPIP_CORE() LibTCPLockCore()
#define UNLOCK_TCPIP_CORE() LibTCPUnlockCore()

static struct netif *netif_add(struct netif *netif, const ip4_addr_t *ipaddr, const ip4_addr_t *netmask,
                               const ip4_addr_t *gw, void *state, netif_init_fn init, netif_input_fn input)
{
    netif->state = state;
    netif->ip_addr = *ipaddr;
    if (init(netif) != ERR_OK)
        return NULL;
    netif->next = netif_list;
    netif_list = netif;
    return netif;
}
static void netif_set_up(struct netif *netif) { netif->flags |= NETIF_FLAG_UP; }
static void netif_set_link_up(struct netif *netif) { netif->flags |= NETIF_FLAG_LINK_UP; }
static void netif_set_link_down(struct netif *netif) { netif->flags &= ~NETIF_FLAG_LINK_UP; }
static void netif_set_default(struct netif *netif) { netif_default = netif; }
static void netif_set_ip6_autoconfig_enabled(struct netif *netif, u8_t enabled) { netif->ip6_autoconfig_enabled = enabled; }
static err_t netif_add_ip6_address(struct netif *netif, const ip6_addr_t *address, s8_t *index) { *index = 1; return ERR_OK; }
static void netif_ip6_addr_set_state(struct netif *netif, s8_t index, u8_t state) { }
static void LibIP6CreateLinkLocal(struct netif *netif) { }
static err_t tcpip_input(struct pbuf *p, struct netif *inp) { return ERR_OK; }
static int Connected = 1;
static void GetInterfaceConnectionStatus(PIP_INTERFACE Interface, PULONG Status) { *Status = Connected ? MIB_IF_OPER_STATUS_OPERATIONAL : 2; }
static err_t TCPSendDataCallback(struct netif *netif, struct pbuf *p, const ip4_addr_t *dest) { return ERR_OK; }
static err_t TCPEthIp6Output(struct netif *netif, struct pbuf *p, const ip6_addr_t *dest) { return ERR_OK; }
static err_t TCPLinkOutput(struct netif *netif, struct pbuf *p) { return ERR_OK; }
static err_t TCPLoopbackOutput6(struct netif *netif, struct pbuf *p, const ip6_addr_t *dest) { return ERR_OK; }
static err_t TCPMldMacFilter(struct netif *netif, const ip6_addr_t *group, int action) { return ERR_OK; }
VOID TCPUpdateInterfaceLinkStatus(PIP_INTERFACE IF);
VOID TCPUpdateInterfaceIPInformation(PIP_INTERFACE IF);
'''

MAIN = r'''
static struct netif Netif;
static IP_INTERFACE Interface;
static UCHAR Mac[6] = { 2, 0, 0, 0, 0, 1 };
static pthread_mutex_t WalkLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t WalkStarted = PTHREAD_COND_INITIALIZER;
static int Walking, Changed;

/* What the tcpip thread reads under the core lock */
static void *TcpipThread(void *Unused)
{
    struct netif *List, *Default;
    u8_t Flags;

    LOCK_TCPIP_CORE();
    List = netif_list;
    Flags = Netif.flags;
    Default = netif_default;
    pthread_mutex_lock(&WalkLock);
    Walking = 1;
    pthread_cond_signal(&WalkStarted);
    pthread_mutex_unlock(&WalkLock);
    usleep(100000);
    Changed = netif_list != List || Netif.flags != Flags || netif_default != Default;
    UNLOCK_TCPIP_CORE();
    return NULL;
}

static void Setup(int Registered)
{
    pthread_mutexattr_t Attributes;

    pthread_mutexattr_init(&Attributes);
    pthread_mutexattr_settype(&Attributes, PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&CoreLock, &Attributes);
    memset(&Netif, 0, sizeof(Netif));
    Interface.TCPContext = &Netif;
    Interface.AddressLength = 6;
    Interface.Address = Mac;
    Interface.MTU = 1500;
    netif_list = netif_default = NULL;
    if (Registered)
    {
        Netif.state = &Interface;
        Netif.ip_addr.addr = 0x0100000A;
        Netif.flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP;
        netif_list = &Netif;
    }
}

/* Exit 0: as expected; 1: changed while the tcpip thread held the core lock; 2: the core lock was taken twice; 3: wrong result */
static int Child(int Case)
{
    pthread_t Thread;

    Setup(Case > 1);
    if (Case)
    {
        pthread_create(&Thread, NULL, TcpipThread, NULL);
        pthread_mutex_lock(&WalkLock);
        while (!Walking)
            pthread_cond_wait(&WalkStarted, &WalkLock);
        pthread_mutex_unlock(&WalkLock);
    }
    alarm(5);
    if (Case <= 1)
        TCPRegisterInterface(&Interface);
    else if (Case == 2)
    {
        Connected = 0;
        TCPUpdateInterfaceLinkStatus(&Interface);
    }
    else
        TCPUpdateInterfaceIPInformation(&Interface);
    if (Case)
        pthread_join(Thread, NULL);
    if (Recursive)
        return 2;
    if (Changed)
        return 1;
    if (Case <= 1 && (netif_list != &Netif || !(Netif.flags & NETIF_FLAG_UP) || !(Netif.flags & NETIF_FLAG_LINK_UP)))
        return 3;
    if (Case == 2 && (Netif.flags & NETIF_FLAG_LINK_UP))
        return 3;
    if (Case == 3 && netif_default != &Netif)
        return 3;
    if (pthread_mutex_trylock(&CoreLock))
        return 2;
    return 0;
}

static int Run(int Case)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Case));
    waitpid(Pid, &Status, 0);
    return WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
}

int main(void)
{
    int Checks = 0, Failures = 0;

#define CHECK(Ok, What) do { Checks++; if (!(Ok)) { Failures++; printf("FAIL %s\n", What); } } while (0)
    CHECK(Run(0) == 0, "a registered interface was not on the netif list, up and with its link up, or left the core lock held");
    CHECK(Run(1) == 0, "registering an interface changed the netif list while the tcpip thread held the core lock");
    CHECK(Run(2) == 0, "a link state update changed the interface while the tcpip thread held the core lock");
    CHECK(Run(3) == 0, "an IP information update changed the interface and the default interface while the tcpip thread held the core lock");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    marker = '\n' + name + '('
    if marker not in source:
        return None
    signature = source.index(marker)
    start = source.rfind('\n\n', 0, signature) + 2
    return start, source[start:source.index('\n}\n', signature) + 3]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (Path(options.root) / 'drivers/network/tcpip/ip/transport/tcp/if.c').read_text(errors='replace').replace('\r\n', '\n')
names = ('TCPSetInterfaceLinkStatus', 'TCPSetInterfaceIPInformation', 'TCPUpdateInterfaceLinkStatus', 'TCPInterfaceInit',
         'TCPRegisterInterface', 'TCPUpdateInterfaceIPInformation')
code = PREFIX + ''.join(text for start, text in sorted(f for f in (function(source, n) for n in names) if f)) + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-o', str(binary), str(path), '-lpthread'], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
