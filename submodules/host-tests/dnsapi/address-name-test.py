# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Refuse each allocation when an address is looked up as a name
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define _Out_
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define HEAP_ZERO_MEMORY 8
#define DNS_TYPE_A 1
#define DNS_TYPE_AAAA 28
#define CopyMemory memcpy
enum { DnsSectionQuestion, DnsCharSetUnicode };
typedef int32_t BOOL, NTSTATUS;
typedef uint16_t WORD, WCHAR;
typedef uint32_t DWORD;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;
typedef union { struct { uint32_t S_addr; } S_un; } IN_ADDR, *PIN_ADDR;
typedef struct { struct { uint8_t Byte[16]; } u; } IN6_ADDR, *PIN6_ADDR;
typedef struct { uint32_t IpAddress; } DNS_A_DATA;
typedef struct { uint8_t Ip6Address[16]; } DNS_AAAA_DATA;
typedef struct { void *pNext; PWSTR pName; WORD wType, wDataLength; struct { struct { DWORD Section, CharSet; } S; } Flags; DWORD dwTtl; struct { DNS_A_DATA A; DNS_AAAA_DATA AAAA; } Data; } DNS_RECORDW, *PDNS_RECORDW;

/* Request number RefuseAt is refused */
static int RefuseAt, Requests, Live;
static void *RtlAllocateHeap(int h, int f, size_t n) { void *p; if (++Requests == RefuseAt) return NULL; p = malloc(n); memset(p, f & HEAP_ZERO_MEMORY ? 0 : 0xA5, n); Live++; return p; }
static void RtlFreeHeap(int h, int f, void *p) { if (p) Live--; free(p); }
#define RtlGetProcessHeap() 0
static size_t wcslen(PCWSTR s) { size_t n = 0; while (s[n]) n++; return n; }
static PWSTR wcscpy(PWSTR d, PCWSTR s) { memcpy(d, s, (wcslen(s) + 1) * sizeof(WCHAR)); return d; }
static NTSTATUS Parse(int Family, PCWSTR s, PCWSTR *End, void *Address) { char t[64]; int i; for (i = 0; s[i]; i++) t[i] = s[i]; t[i] = 0; if (inet_pton(Family, t, Address) != 1) return -1; *End = s + i; return 0; }
#define RtlIpv4StringToAddressW(s, b, e, a) Parse(AF_INET, s, e, a)
#define RtlIpv6StringToAddressW(s, e, a) Parse(AF_INET6, s, e, a)
'''

MAIN = r'''
static int Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); return 1; }
static int Lookup(PCWSTR Name, WORD Type, const void *Address, size_t Length)
{
    PDNS_RECORDW r = CreateRecordForIpAddress(Name, Type);
    if (RefuseAt && Requests < RefuseAt) return 5;
    if (!r) return Live ? Fail("loses memory") : RefuseAt ? 0 : Fail("gives no record");
    if (RefuseAt) return Fail("gives a record without enough memory");
    if (!r->pName || r->pName == Name || memcmp(r->pName, Name, (wcslen(Name) + 1) * sizeof(WCHAR))) return Fail("gives another name");
    if (r->wType != Type || r->wDataLength != Length || memcmp(&r->Data.A, Address, Length) * (Type == DNS_TYPE_A) || memcmp(&r->Data.AAAA, Address, Length) * (Type != DNS_TYPE_A)) return Fail("gives another address");
    RtlFreeHeap(0, 0, r->pName); RtlFreeHeap(0, 0, r);
    return Live ? Fail("loses memory") : 0;
}
static const uint8_t V4[] = {192, 0, 2, 7}, V6[] = {0x20, 1, 0xd, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7};
static int Ipv4(void) { return Lookup(u"192.0.2.7", DNS_TYPE_A, V4, sizeof(V4)); }
static int Ipv6(void) { return Lookup(u"2001:db8::7", DNS_TYPE_AAAA, V6, sizeof(V6)); }
static int Host(void) { return CreateRecordForIpAddress(u"host", DNS_TYPE_A) || Requests ? Fail("gives a record for a host name") : RefuseAt ? 5 : 0; }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    return Result;
}
static void Case(const char *Name, int (*Test)(void), int Expected)
{
    int Bad = 0, Result;
    for (RefuseAt = 0; RefuseAt < 20; RefuseAt++)
    {
        pid_t Child;
        fflush(stdout);
        Child = fork();
        if (!Child) { alarm(10); Result = Test(); fflush(stdout); _exit(Result); }
        Result = WaitForCase(Child);
        if (WIFEXITED(Result) && WEXITSTATUS(Result) == 5) break;
        if (WIFSIGNALED(Result)) printf("  request %d refused: ends with signal %d\n", RefuseAt, WTERMSIG(Result));
        if (Result) Bad++;
    }
    if (RefuseAt != Expected + 1) { printf("  %d requests instead of %d\n", RefuseAt - 1, Expected); Bad++; }
    Cases++; if (Bad) Failures++;
    printf("%s %s\n", Bad ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("an IPv4 address", Ipv4, 2);
    Case("an IPv6 address", Ipv6, 2);
    Case("a host name", Host, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'dll/win32/dnsapi/query.c').read_text(errors='replace').replace('\r\n', '\n')
code = [PREFIX] + [re.search(r'(?m)^static\n\w+\n' + name + r'\(.*?^\}\n', source, re.S).group(0) for name in ('ParseIpv4Address', 'ParseIpv6Address', 'CreateRecordForIpAddress')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-builtin', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
