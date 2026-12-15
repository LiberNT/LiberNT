# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Refuse each allocation when the token information of a logon is made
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
#define ERR(...) ((void)0)
#define WARN(...) ((void)0)
#define TRACE(...) ((void)0)
#define ASSERT(x) do { if (!(x)) Fail("ASSERT(" #x ")"); } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define ANYSIZE_ARRAY 1
#define SECURITY_NT_AUTHORITY {0, 0, 0, 0, 0, 5}
enum { SE_GROUP_MANDATORY = 1, SE_GROUP_ENABLED_BY_DEFAULT = 2, SE_GROUP_ENABLED = 4 };
enum { SECURITY_NULL_RID = 0, SECURITY_AUTHENTICATED_USER_RID = 11, SECURITY_BUILTIN_DOMAIN_RID = 32, DOMAIN_GROUP_RID_USERS = 513, DOMAIN_ALIAS_RID_USERS = 545 };
typedef int32_t NTSTATUS, BOOL;
typedef uint32_t ULONG, DWORD;
typedef uint8_t UCHAR;
typedef void *PSID, *PRPC_SID;
typedef struct { UCHAR Value[6]; } SID_IDENTIFIER_AUTHORITY;
typedef struct { UCHAR Revision, SubAuthorityCount; SID_IDENTIFIER_AUTHORITY IdentifierAuthority; ULONG SubAuthority[1]; } SID;
typedef struct { PSID Sid; ULONG Attributes; } SID_AND_ATTRIBUTES;
typedef struct { ULONG GroupCount; SID_AND_ATTRIBUTES Groups[ANYSIZE_ARRAY]; } TOKEN_GROUPS, *PTOKEN_GROUPS;
typedef struct { SID_AND_ATTRIBUTES User; } TOKEN_USER, *PTOKEN_USER;
typedef struct { PSID PrimaryGroup; } TOKEN_PRIMARY_GROUP, *PTOKEN_PRIMARY_GROUP;
typedef struct { ULONG LowPart; int32_t HighPart; } TIME;
typedef struct { TIME ExpirationTime; TOKEN_USER User; PTOKEN_GROUPS Groups; TOKEN_PRIMARY_GROUP PrimaryGroup; struct { void *DefaultDacl; } DefaultDacl; } LSA_TOKEN_INFORMATION_V1, *PLSA_TOKEN_INFORMATION_V1;
typedef struct { struct { TIME AccountExpires; ULONG UserId, PrimaryGroupId; } All; } SAMPR_USER_INFO_BUFFER, *PSAMPR_USER_INFO_BUFFER;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
/* Request number RefuseAt is refused. Lsass gives memory that is zero, and frees SIDs of both allocators with the same routine. */
static int RefuseAt, Requests, Live;
static void *Blocks[40];
static void *Allocate(ULONG n) { int i; if (++Requests == RefuseAt) return NULL; for (i = 0; Blocks[i]; i++) ; Live++; return Blocks[i] = calloc(1, n); }
static void Free(void *p) { int i; for (i = 0; i < 40; i++) if (p && Blocks[i] == p) { free(p); Blocks[i] = NULL; Live--; return; } Fail("frees something that is not allocated"); }
static struct { void *(*AllocateLsaHeap)(ULONG); void (*FreeLsaHeap)(void *); } DispatchTable = {Allocate, Free};
#define RtlCopyMemory memcpy
#define RtlLengthRequiredSid(n) (8 + 4 * (ULONG)(n))
#define RtlSubAuthorityCountSid(s) (&((SID *)(s))->SubAuthorityCount)
#define RtlSubAuthoritySid(s, i) (&((SID *)(s))->SubAuthority[i])
static NTSTATUS RtlAllocateAndInitializeSid(SID_IDENTIFIER_AUTHORITY *a, UCHAR n, ULONG r0, ULONG r1, ULONG r2, ULONG r3, ULONG r4, ULONG r5, ULONG r6, ULONG r7, PSID *Out)
{
    SID *s = Allocate(RtlLengthRequiredSid(n));
    if (!s) return STATUS_NO_MEMORY;
    s->Revision = 1; s->SubAuthorityCount = n; s->IdentifierAuthority = *a; s->SubAuthority[0] = r0; if (n > 1) ((volatile ULONG *)s->SubAuthority)[1] = r1; *Out = s;
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
static struct { UCHAR Revision, Count; SID_IDENTIFIER_AUTHORITY Authority; ULONG Sub[8]; } Computer = {1, 4, {SECURITY_NT_AUTHORITY}, {21, 11, 12, 13}}, Nt = {1, 0, {SECURITY_NT_AUTHORITY}}, Long = {1, 8, {SECURITY_NT_AUTHORITY}, {21, 1, 2, 3, 4, 5, 6, 7}};
static int Ends(PSID p, UCHAR Count, ULONG Rid) { volatile ULONG *s = ((SID *)p)->SubAuthority; return p && *RtlSubAuthorityCountSid(p) == Count && s[Count - 1] == Rid; }
static int Make(void *Domain, UCHAR Count, ULONG User, ULONG Primary, BOOL Special)
{
    SAMPR_USER_INFO_BUFFER Info = {{{1, 2}, User, Primary}};
    PLSA_TOKEN_INFORMATION_V1 Token = NULL;
    NTSTATUS Status = BuildTokenInformationBuffer(&Token, Domain, &Info, Special);
    ULONG i;
    if (RefuseAt && Requests < RefuseAt) return 5;
    if (RefuseAt || Domain == &Long)
    {
        if (NT_SUCCESS(Status)) Fail("reports success for a token that is not complete");
        if (Token) Fail("gives a token that it failed to make");
        if (Live) Fail("loses memory");
        return 0;
    }
    if (Status || !Token) Fail("fails");
    if (!Ends(Token->User.User.Sid, Count, User) || !Ends(Token->PrimaryGroup.PrimaryGroup, Count, Primary)) Fail("gives another user or primary group");
    if (Token->Groups->GroupCount != (Special ? 3 : 2) || !Ends(Token->Groups->Groups[0].Sid, Count, Special ? User : DOMAIN_GROUP_RID_USERS)) Fail("gives another first group");
    if (Special && !Ends(Token->Groups->Groups[1].Sid, 2, DOMAIN_ALIAS_RID_USERS)) Fail("leaves the Users group out");
    if (!Ends(Token->Groups->Groups[Token->Groups->GroupCount - 1].Sid, 1, SECURITY_AUTHENTICATED_USER_RID)) Fail("leaves the Authenticated Users out");
    for (i = 0; i < Token->Groups->GroupCount; i++) { if (Token->Groups->Groups[i].Attributes != 7) Fail("gives other attributes"); Free(Token->Groups->Groups[i].Sid); }
    Free(Token->Groups); Free(Token->User.User.Sid); Free(Token->PrimaryGroup.PrimaryGroup); Free(Token);
    if (Live) Fail("loses memory");
    return 0;
}
static int User(void) { return Make(&Computer, 5, 1000, DOMAIN_GROUP_RID_USERS, FALSE); }
static int Service(void) { return Make(&Nt, 1, 19, 19, TRUE); }
static int TooLong(void) { return RefuseAt ? 5 : Make(&Long, 9, 1000, DOMAIN_GROUP_RID_USERS, FALSE); }
static int GroupsTooLong(void)
{
    PTOKEN_GROUPS Groups = NULL;
    if (RefuseAt) return 5;
    if (NT_SUCCESS(BuildTokenGroups(&Groups, &Long, 1000, FALSE)) || NT_SUCCESS(BuildTokenGroups(&Groups, &Long, 1000, TRUE))) Fail("reports success for a group without a SID");
    return 0;
}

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
        if (Result) { Bad++; printf("  request %d refused\n", RefuseAt); }
    }
    if (RefuseAt != Expected + 1) { printf("  %d requests instead of %d\n", RefuseAt - 1, Expected); Bad++; }
    Cases++; if (Bad) Failures++;
    printf("%s %s\n", Bad ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("the token of a user", User, 6);
    Case("the token of a service account", Service, 7);
    Case("a domain SID that cannot be longer", TooLong, 0);
    Case("groups of a domain SID that cannot be longer", GroupsTooLong, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'dll/win32/msv1_0/msv1_0.c').read_text(errors='replace').replace('\r\n', '\n')
names = ('AppendRidToSid', 'BuildTokenUser', 'BuildTokenPrimaryGroup', 'BuildTokenGroups', 'BuildTokenInformationBuffer')
code = [PREFIX] + [re.search(r'(?m)^static\n\w+\n' + name + r'\(.*?^\}\n', source, re.S).group(0) for name in names] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
