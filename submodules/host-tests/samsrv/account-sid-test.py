# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Refuse each allocation when the SID of a new account is made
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
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#define TRACE(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_REGISTRY_IO_FAILED ((NTSTATUS)0xC000014D)
#define MAXLONGLONG 0x7fffffffffffffffLL
enum { REG_SZ = 1, REG_BINARY = 3, REG_DWORD = 4, KEY_ALL_ACCESS = 0xF003F, DOMAIN_GROUP_RID_USERS = 513, SE_GROUP_MANDATORY = 1, SE_GROUP_ENABLED_BY_DEFAULT = 2, SE_GROUP_ENABLED = 4 };
typedef int32_t NTSTATUS;
typedef uint32_t ULONG, *PULONG;
typedef uint16_t USHORT, *PUSHORT;
typedef uint8_t UCHAR, BOOLEAN;
typedef wchar_t WCHAR, *LPWSTR;
typedef const wchar_t *LPCWSTR;
typedef void *PSID, *HANDLE, *PSECURITY_DESCRIPTOR, *LPVOID;
typedef struct { int64_t QuadPart; } TIME;
typedef struct { ULONG Version, Reserved; TIME LastLogon, LastLogoff, PasswordLastSet, AccountExpires, LastBadPasswordTime; ULONG UserId, PrimaryGroupId, UserAccountControl; USHORT CountryCode, CodePage, BadPasswordCount, LogonCount, AdminCount, OperatorCount; } SAM_USER_FIXED_DATA;
typedef struct { ULONG RelativeId, Attributes; } GROUP_MEMBERSHIP;
typedef struct { UCHAR Value[6]; } SID_IDENTIFIER_AUTHORITY;
typedef struct { UCHAR Revision, SubAuthorityCount; SID_IDENTIFIER_AUTHORITY IdentifierAuthority; ULONG SubAuthority[8]; } SID;
typedef struct { SID *Sid; } SAM_DB_OBJECT, *PSAM_DB_OBJECT;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
/* Request number RefuseAt is refused */
static int RefuseAt, Requests, Live, Keys, Values, NoKeys;
static void *RtlAllocateHeap(int h, int f, size_t n) { void *p; if (++Requests == RefuseAt) return NULL; p = malloc(n); memset(p, 0xA5, n); Live++; return p; }
static void RtlFreeHeap(int h, int f, void *p) { if (p) Live--; free(p); }
#define RtlGetProcessHeap() 0
#define RtlSubAuthorityCountSid(s) (&((SID *)(s))->SubAuthorityCount)
#define RtlSubAuthoritySid(s, i) (&((SID *)(s))->SubAuthority[i])
#define RtlIdentifierAuthoritySid(s) (&((SID *)(s))->IdentifierAuthority)
static NTSTATUS RtlAllocateAndInitializeSid(SID_IDENTIFIER_AUTHORITY *a, UCHAR n, ULONG r0, ULONG r1, ULONG r2, ULONG r3, ULONG r4, ULONG r5, ULONG r6, ULONG r7, PSID *Out)
{
    ULONG r[8] = {r0, r1, r2, r3, r4, r5, r6, r7};
    SID *s = RtlAllocateHeap(0, 0, sizeof(SID));
    if (!s) return STATUS_NO_MEMORY;
    s->Revision = 1; s->SubAuthorityCount = n; s->IdentifierAuthority = *a; memcpy(s->SubAuthority, r, 4 * n); *Out = s;
    return STATUS_SUCCESS;
}
static NTSTATUS SampGetObjectAttribute(PSAM_DB_OBJECT o, LPCWSTR n, PULONG t, void *d, PULONG l) { ULONG Size = 8 + 4 * o->Sid->SubAuthorityCount; if (!d) { *l = Size; return STATUS_BUFFER_OVERFLOW; } memcpy(d, o->Sid, Size); return STATUS_SUCCESS; }
static int IsAccount(SID *s) { return s->SubAuthorityCount == 5 && s->SubAuthority[0] == 21 && s->SubAuthority[3] == 13 && s->SubAuthority[4] == 1000; }
/* The security descriptor holds a copy of the SID */
static NTSTATUS SampCreateUserSD(PSID s, PSECURITY_DESCRIPTOR *Sd, PULONG l) { if (!IsAccount(s)) Fail("protects another account"); if (!(*Sd = RtlAllocateHeap(0, 0, 100))) return STATUS_INSUFFICIENT_RESOURCES; *l = 100; return STATUS_SUCCESS; }
#define SampSetupDenyPasswordChange(s) ((void)0)
#define _swprintf(b, f, n) swprintf(b, 32, f, n)
int swprintf(wchar_t *, size_t, const wchar_t *, ...);
size_t wcslen(const wchar_t *);
static NTSTATUS SampRegCreateKey(HANDLE k, LPCWSTR n, int a, HANDLE *Out) { if (NoKeys) return STATUS_REGISTRY_IO_FAILED; Keys++; *Out = &Keys; return STATUS_SUCCESS; }
#define SampRegOpenKey SampRegCreateKey
static void SampRegCloseKey(HANDLE *k) { if (*k) Keys--; *k = NULL; }
static NTSTATUS SampRegSetValue(HANDLE k, LPCWSTR n, int t, void *d, ULONG l) { Values++; return STATUS_SUCCESS; }
static NTSTATUS SampRegDeleteKey(HANDLE k, LPCWSTR n) { return STATUS_SUCCESS; }
'''

MAIN = r'''
static SID Domain = {1, 4, {{0, 0, 0, 0, 0, 5}}, {21, 11, 12, 13}}, Long = {1, 8, {{0, 0, 0, 0, 0, 5}}, {21, 1, 2, 3, 4, 5, 6, 7}};
static int Create(SID *From)
{
    SAM_DB_OBJECT Object = {From};
    PSID Sid = NULL;
    NTSTATUS Status = SampCreateAccountSid(&Object, 1000, &Sid);
    if (RefuseAt && Requests < RefuseAt) return 5;
    if (RefuseAt || From == &Long) { if (Status != STATUS_INSUFFICIENT_RESOURCES) Fail("reports success without a SID"); if (Sid) Fail("gives a SID that it did not make"); }
    else { if (Status || !IsAccount(Sid)) Fail("gives another SID"); RtlFreeHeap(0, 0, Sid); }
    if (Live) Fail("loses memory");
    return 0;
}
static int Account(void) { return Create(&Domain); }
static int TooLong(void) { return RefuseAt ? 5 : Create(&Long); }
static int Setup(void)
{
    NTSTATUS Status = SampSetupCreateUserAccount(NULL, L"User", L"Comment", &Domain, 1000, 0x210, TRUE);
    if (RefuseAt && Requests < RefuseAt) return 5;
    if (Status != (NoKeys ? STATUS_REGISTRY_IO_FAILED : RefuseAt ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS)) Fail("returns another status");
    if (RefuseAt && Values) Fail("writes an account without its SID");
    if (!RefuseAt && !NoKeys && Values != 16) Fail("writes another number of values");
    if (Keys) Fail("leaves a key open");
    if (Live) Fail("loses memory");
    return 0;
}
static int SetupWithoutKey(void) { NoKeys = 1; return RefuseAt ? 5 : Setup(); }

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
    Case("the SID of a new account", Account, 2);
    Case("a SID that cannot be longer", TooLong, 0);
    Case("an account that Setup makes", Setup, 2);
    Case("an account whose key cannot be made", SetupWithoutKey, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'dll/win32/samsrv'


def function(name, head):
    return re.search(r'(?m)^(?:static\n)?' + head + r'\(.*?^\}\n', (folder / name).read_text(errors='replace').replace('\r\n', '\n'), re.S).group(0)


code = [PREFIX, function('utils.c', 'PSID\nAppendRidToSid'), function('domain.c', 'NTSTATUS\nSampCreateAccountSid'), function('setup.c', 'NTSTATUS\nSampSetupCreateUserAccount'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-ftrivial-auto-var-init=pattern', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
