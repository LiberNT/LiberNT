# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Refuse each allocation when a group is added to a token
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
#define TRUE 1
#define FALSE 0
#define ERR(...) ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define HEAP_ZERO_MEMORY 8
#define ANYSIZE_ARRAY 1
enum { SE_GROUP_MANDATORY = 1, SE_GROUP_ENABLED_BY_DEFAULT = 2, SE_GROUP_ENABLED = 4 };
typedef int32_t NTSTATUS;
typedef uint32_t ULONG, *PULONG;
typedef uint8_t UCHAR, *PUCHAR;
typedef void *PSID;
typedef struct { UCHAR Value[6]; } SID_IDENTIFIER_AUTHORITY;
typedef struct { UCHAR Revision, SubAuthorityCount; SID_IDENTIFIER_AUTHORITY IdentifierAuthority; ULONG SubAuthority[8]; } SID;
typedef struct { PSID Sid; ULONG Attributes; } SID_AND_ATTRIBUTES;
typedef struct { ULONG GroupCount; SID_AND_ATTRIBUTES Groups[ANYSIZE_ARRAY]; } TOKEN_GROUPS, *PTOKEN_GROUPS;

/* Request number RefuseAt is refused */
static int RefuseAt, Requests, Live;
static void *RtlAllocateHeap(int h, int f, size_t n) { void *p; if (++Requests == RefuseAt) return NULL; p = malloc(n); memset(p, f & HEAP_ZERO_MEMORY ? 0 : 0xA5, n); Live++; return p; }
static void RtlFreeHeap(int h, int f, void *p) { if (p) Live--; free(p); }
#define RtlGetProcessHeap() 0
#define RtlSubAuthorityCountSid(s) (&((SID *)(s))->SubAuthorityCount)
#define RtlSubAuthoritySid(s, i) (&((SID *)(s))->SubAuthority[i])
#define RtlIdentifierAuthoritySid(s) (&((SID *)(s))->IdentifierAuthority)
#define RtlEqualSid(a, b) (!memcmp(a, b, 8 + 4 * ((SID *)(a))->SubAuthorityCount))
static NTSTATUS RtlAllocateAndInitializeSid(SID_IDENTIFIER_AUTHORITY *a, UCHAR n, ULONG r0, ULONG r1, ULONG r2, ULONG r3, ULONG r4, ULONG r5, ULONG r6, ULONG r7, PSID *Out)
{
    ULONG r[8] = {r0, r1, r2, r3, r4, r5, r6, r7};
    SID *s = RtlAllocateHeap(0, 0, sizeof(SID));
    if (!s) return STATUS_NO_MEMORY;
    s->Revision = 1; s->SubAuthorityCount = n; s->IdentifierAuthority = *a; memcpy(s->SubAuthority, r, 4 * n); *Out = s;
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static SID Domain = {1, 1, {{0, 0, 0, 0, 0, 5}}, {32}}, Long = {1, 8, {{0, 0, 0, 0, 0, 5}}, {21, 1, 2, 3, 4, 5, 6, 7}};
static PTOKEN_GROUPS Groups;
static void Is(ULONG n, const ULONG *Rids)
{
    ULONG i;
    if (n ? !Groups || Groups->GroupCount != n : Groups != NULL) Fail("the token has another number of groups");
    for (i = 0; i < n; i++)
    {
        SID *s = Groups->Groups[i].Sid;
        if (!s || s->SubAuthorityCount != 2 || s->SubAuthority[0] != 32 || s->SubAuthority[1] != Rids[i] || Groups->Groups[i].Attributes != 7) Fail("the token has another group");
    }
    if (Live != (n ? (int)n + 1 : 0)) Fail("loses memory");
}
/* Groups that the token has already, then the one that is added */
static int Add(int Had, ULONG Rid, int After)
{
    static const ULONG Rids[] = {544, 545, 546};
    int At = RefuseAt, i;
    NTSTATUS Status;
    RefuseAt = 0;
    for (i = 0; i < Had; i++) if (LsapAppendSidToGroups(&Groups, &Domain, Rids[i])) Fail("cannot prepare the token");
    RefuseAt = At; Requests = 0;
    Status = LsapAppendSidToGroups(&Groups, &Domain, Rid);
    if (At && Requests < At) return 5;
    if (Status != (At ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS)) Fail("returns another status");
    Is(At ? Had : After, Rids);
    return 0;
}
static int First(void) { return Add(0, 544, 1); }
static int Another(void) { return Add(2, 546, 3); }
static int Again(void) { return Add(2, 545, 2); }
static int TooLong(void) { if (RefuseAt) return 5; if (LsapAppendSidToGroups(&Groups, &Long, 544) != STATUS_INSUFFICIENT_RESOURCES || Groups || Live) Fail("makes a SID that is too long"); return 0; }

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
    Case("the first group of a token", First, 2);
    Case("another group of a token", Another, 2);
    Case("a group that the token has already", Again, 1);
    Case("a SID that cannot be longer", TooLong, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'dll/win32/lsasrv'
utils, package = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('utils.c', 'authpackage.c'))
code = [PREFIX, re.search(r'(?m)^PSID\nLsapAppendRidToSid\(.*?^\}\n', utils, re.S).group(0)]
code += [re.search(r'(?m)^static\nNTSTATUS\nLsapAppendSidToGroups\(.*?^\}\n', package, re.S).group(0), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-ftrivial-auto-var-init=pattern', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
