# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check how many IP fragments lwIP holds, and that large datagrams still arrive
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

# Stands in for arch/cc.h of the driver
ARCH = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int KEVENT, KSPIN_LOCK, KSEMAPHORE;
typedef void *PVOID;
typedef struct { void *Flink, *Blink; } LIST_ENTRY;
#define BYTE_ORDER LITTLE_ENDIAN
#define LWIP_PLATFORM_DIAG(x) ((void)0)
#define LWIP_PLATFORM_ASSERT(x) (printf("  assertion: %s\n", x), fflush(stdout), abort())
#define PACK_STRUCT_STRUCT
#define PACK_STRUCT_BEGIN _Pragma("pack(push, 1)")
#define PACK_STRUCT_END _Pragma("pack(pop)")
#define SYS_ARCH_DECL_PROTECT(l) int l = 0
#define SYS_ARCH_PROTECT(l) ((void)(l))
#define SYS_ARCH_UNPROTECT(l) ((void)(l))
void *Take(size_t n);
void Give(void *p);
/* Whatever name lwIP has for its allocator, it ends up here */
#define malloc(n) Take(n)
#define free(p) Give(p)
'''

MAIN = r'''
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
/* More than any datagram needs that was cut for a legal MTU, and still only a few megabytes */
#define MANY 4096
static int Buffers, Most, Bound = MANY;
static unsigned char Byte(unsigned i) { return (i * 7 + i / 251) & 0xFF; }
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Few(void) { if (!Most) Fail("no buffer was counted"); if (Most > Bound) printf("  %d buffers held at a time\n", Most); return Most <= Bound; }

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
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
#include "lwip/opt.h"
#include "lwip/pbuf.h"
#include "lwip/ip.h"
#include "lwip/icmp6.h"
#include "lwip/ip4_frag.h"
#include "lwip/ip6_frag.h"
#include "lwip/inet_chksum.h"
#include "lwip/stats.h"
#include "lwip/nd6.h"
#include "lwip/tcpip.h"
#include "lwip/priv/tcp_priv.h"
#undef malloc
#undef free
/* One block is a fragment or a datagram */
void *Take(size_t n) { if (++Buffers > Most) Most = Buffers; return malloc(n); }
void Give(void *p) { if (p) Buffers--; free(p); }
struct ip_globals ip_data;
struct stats_ lwip_stats;
u16_t inet_chksum(const void *d, u16_t n) { return 0; }
u16_t lwip_htons(u16_t x) { return __builtin_bswap16(x); }
u32_t lwip_htonl(u32_t x) { return __builtin_bswap32(x); }
/* Nothing is sent, and there are no connections */
struct tcp_pcb *tcp_active_pcbs;
void tcp_free_ooseq(struct tcp_pcb *pcb) { }
err_t tcpip_try_callback(tcpip_callback_fn f, void *c) { return ERR_OK; }
u16_t nd6_get_destination_mtu(const ip6_addr_t *a, struct netif *n) { return 1280; }
err_t ip6_output_if_src(struct pbuf *p, const ip6_addr_t *s, const ip6_addr_t *d, u8_t h, u8_t t, u8_t n, struct netif *i) { return ERR_OK; }
static int Reports;
static unsigned char Expected[64];
void icmp6_time_exceeded_with_addrs(struct pbuf *p, enum icmp6_te_code c, const ip6_addr_t *s, const ip6_addr_t *d)
{
    Reports++;
    if (p->len < 56 || memcmp(p->payload, Expected, 56)) Fail("the report does not carry the packet that was received");
}
/* What ip6_input and ip4_input do with a fragment: n is the length that arrived, or 0 */
static int Send6(int Id, unsigned Offset, unsigned Size, int More)
{
    struct pbuf *p = pbuf_alloc(PBUF_LINK, 48 + Size, PBUF_RAM), *q;
    unsigned char *b = p->payload, *d;
    struct ip6_hdr *Transport;
    u8_t *Next;
    unsigned n, Skip;
    memset(b, 0, 48);
    b[0] = 0x60; b[4] = (8 + Size) >> 8; b[5] = 8 + Size; b[6] = IP6_NEXTH_FRAGMENT; b[7] = 64;
    for (int i = 8; i < 40; i++) b[i] = 0x20 + i;
    b[40] = 17; b[42] = Offset >> 8; b[43] = (Offset & 0xF8) | More; b[44] = 0x5A; b[45] = 0xA5; b[46] = Id >> 8; b[47] = Id;
    for (unsigned i = 0; i < Size; i++) b[48 + i] = Byte(Offset + i);
    if (Offset == 0 && Size >= 8) { memcpy(Expected, b, 56); Expected[46] = b[46]; }
    ip_data.current_ip6_header = (struct ip6_hdr *)b;
    ip_addr_copy_from_ip6_packed(ip_data.current_iphdr_src, ip_data.current_ip6_header->src);
    ip_addr_copy_from_ip6_packed(ip_data.current_iphdr_dest, ip_data.current_ip6_header->dest);
    pbuf_remove_header(p, 40);
    p = ip6_reass(p, &Transport, &Next);
    if (!p) return 0;
    Skip = Transport ? 0 : 40;
    n = p->tot_len - Skip;
    d = malloc(p->tot_len);
    pbuf_copy_partial(p, d, p->tot_len, 0);
    for (unsigned i = 0; i < n; i++) if (d[Skip + i] != Byte(i)) Fail("the datagram has wrong data");
    free(d); pbuf_free(p);
    return n;
}
static int Send4(int Id, unsigned Offset, unsigned Size, int More)
{
    struct pbuf *p = pbuf_alloc(PBUF_LINK, 20 + Size, PBUF_RAM);
    unsigned char *b = p->payload, *d;
    unsigned n;
    memset(b, 0, 20);
    b[0] = 0x45; b[2] = (20 + Size) >> 8; b[3] = 20 + Size; b[4] = Id >> 8; b[5] = Id; b[6] = Offset >> 11 | More << 5; b[7] = Offset >> 3; b[12] = 1; b[16] = 2;
    for (unsigned i = 0; i < Size; i++) b[20 + i] = Byte(Offset + i);
    p = ip4_reass(p);
    if (!p) return 0;
    n = p->tot_len - 20;
    d = malloc(p->tot_len);
    pbuf_copy_partial(p, d, p->tot_len, 0);
    for (unsigned i = 0; i < n; i++) if (d[20 + i] != Byte(i)) Fail("the datagram has wrong data");
    free(d); pbuf_free(p);
    return n;
}
static int (*Send)(int, unsigned, unsigned, int);
static int Whole(int Id, unsigned Mtu, int Backwards)
{
    unsigned Header = Send == Send6 ? 48 : 20, Largest = Send == Send6 ? 65535 : 65515;
    unsigned Step = (Mtu - Header) & ~7, Count = (Largest + Step - 1) / Step, n = 0;
    for (unsigned i = 0; i < Count; i++)
    {
        unsigned o = (Backwards ? Count - 1 - i : i) * Step;
        n = Send(Id, o, o + Step < Largest ? Step : Largest - o, o + Step < Largest);
    }
    if (n != Largest) { printf("  MTU %u: the datagram did not arrive\n", Mtu); return 0; }
    return 1;
}
static void Flood(int Count) { for (int i = 0; i < Count; i++) Send(1000 + i, 1480, 1448, 1); }
static void Expire(void) { for (int i = 0; i < 100; i++) { ip6_reass_tmr(); ip_reass_tmr(); } }
static int Clean(void) { Expire(); if (Buffers) printf("  %d buffers are lost\n", Buffers); return !Buffers; }
/* A datagram has a block of its own besides those of its fragments */
static int ManyDatagrams(void) { Bound = 2 * MANY; Flood(10000); return Few() && Clean(); }
static int OneDatagram(void) { for (int i = 0; i < 8000; i++) Send(5, i * 8, 8, 1); return Few() && Clean(); }
static int AnyMtu(void) { static const unsigned Mtu[] = {9000, 1500, 1280, 576, 296, 100}; for (int i = 0; i < 6; i++) if (!Whole(i, Mtu[i], 0) || !Whole(i, Mtu[i], 1) || Buffers) return 0; return 1; }
static int AfterMany(void) { Bound = 2 * MANY; Flood(10000); return Whole(7, 1500, 0) && Whole(8, 100, 1) && Few() && Clean(); }
static int DuringMany(void) { unsigned o, n = 0; for (o = 0; o < 40 * 1448; o += 1448) { Send(7, o, 1448, 1); Flood(30); } n = Send(7, o, 8, 0); return n == 40 * 1448 + 8 && Clean(); }
static int Order(void) { Send(7, 0, 8, 1); Flood(10000); Send(8, 0, 8, 1); if (Send(8, 8, 8, 0) != 16) return 0; return !Send(7, 8, 8, 0); }
static int Report(void) { Send6(0x1234, 0, 16, 1); Send6(0x1234, 24, 8, 1); Expire(); return Reports == 1 && !Buffers; }
static int ReportFull(void) { Send = Send6; Send6(0x1234, 0, 16, 1); Flood(10000); return Reports == 1 && Clean(); }

static void Both(const char *What, int (*Test)(void))
{
    char Name[100];
    Send = Send6; snprintf(Name, sizeof(Name), "lwIP, IPv6: %s", What); Case(Name, Test);
    Send = Send4; snprintf(Name, sizeof(Name), "lwIP, IPv4: %s", What); Case(Name, Test);
}
int main(void)
{
    Both("many unfinished datagrams", ManyDatagrams);
    Both("many fragments of one datagram", OneDatagram);
    Both("65535 bytes at every MTU", AnyMtu);
    Both("65535 bytes after many unfinished datagrams", AfterMany);
    Both("a large datagram among unfinished ones", DuringMany);
    Both("the oldest datagram is given up", Order);
    Case("lwIP, IPv6: the report of a datagram that timed out", Report);
    Case("lwIP, IPv6: the report of a datagram that was given up", ReportFull);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
tcpip = options.root.resolve() / 'drivers/network/tcpip'
core = tcpip / 'lwip/src/core'
with tempfile.TemporaryDirectory() as name:
    temp = Path(name)
    (temp / 'arch').mkdir()
    (temp / 'arch/cc.h').write_text(ARCH)
    (temp / 'test.c').write_text(MAIN)
    sources = [temp / 'test.c', *(core / n for n in ('ipv6/ip6_frag.c', 'ipv4/ip4_frag.c', 'pbuf.c', 'memp.c', 'mem.c'))]
    include = [temp, tcpip / 'lwip/src/include', tcpip / 'include/lwip']
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing',
                    *(f'-I{i}' for i in include), '-o', str(temp / 'test'), *map(str, sources)], check=True)
    raise SystemExit(subprocess.run([str(temp / 'test')]).returncode)
