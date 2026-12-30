/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WSL interpreter, launch policy, packet and connection lifecycle checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>
#include "subsystems/linux/lxcore/lxcore.h"
#define RtlEqualSid(a, b) (!memcmp((a), (b), sizeof(((LX_OWNER *)0)->Sid)))
static FAST_MUTEX LxBrokerLock;
static SIZE_T LxMountTargetLength(PLX_MOUNT Mount);
static BOOLEAN LxMountIsBelow(PLX_MOUNT Mount, PLX_MOUNT Ancestor);

#undef ASSERT
#define ASSERT(e) do { if (!(e)) abort(); } while (0)
#undef KeGetCurrentThread
#define KeGetCurrentThread() ((PKTHREAD)&LxBrokerLock)
#include "interop_owner.h"
#include "interop_mount.h"
#include "interop_env.h"
#include "../../../subsystems/linux/include/lxinterop.h"

static unsigned Checks, Failures;
#define Check(e) do { Checks++; if (!(e)) { printf("%d: %s\n", __LINE__, #e); Failures++; } } while (0)

static void
Quoting(void)
{
    static const struct { const wchar_t *Arg, *Text; } Cases[] = {
        {L"", L"\"\""}, {L"a b", L"\"a b\""}, {L"a\tb", L"\"a\tb\""},
        {L"a\"b", L"\"a\\\"b\""}, {L"x\\", L"\"x\\\\\""},
        {L"x\\\"y", L"\"x\\\\\\\"y\""}, {L"a\\\\b", L"\"a\\\\b\""},
        {L"&|<>^%", L"\"&|<>^%\""}, {L"\x03bb", L"\"\x03bb\""}
    };
    static wchar_t Buffer[32767], Long[32766];
    unsigned i;
    for (i = 0; i < sizeof(Cases) / sizeof(*Cases); i++)
    {
        size_t At = 0;
        Check(LxQuote(Buffer, 32767, &At, Cases[i].Arg));
        Check(!memcmp(Buffer, Cases[i].Text, (At + 1) * sizeof(*Buffer)));
        size_t Limit = At;
        At = 0;
        Check(!LxQuote(Buffer, Limit, &At, Cases[i].Arg));
    }
    for (i = 0; i < 32765; i++)
        Long[i] = 'x';
    size_t At = 0;
    Check(!LxQuote(Buffer, 32767, &At, Long));
    At = 0;
    Long[32764] = 0;
    Check(LxQuote(Buffer, 32767, &At, Long));
    Check(LxBatchSafe(L"abc-_.012"));
    Check(!LxBatchSafe(L"%var%"));
    Check(!LxBatchSafe(L"a&b"));
    Check(!LxBatchSafe(L"!x!"));
    Check(!LxBatchSafe(L"\"a"));
}

static void
Configuration(void)
{
    char Conf[] = "[boot]\nenabled=false\n[Interop]\r\n enabled = false ; comment\r\nappendWindowsPath=True\n";
    char Bad[] = "[interop]\nenabled=trux\nappendWindowsPath=0";
    char Map[128];
    char Maps[] = "/tools\0X:\0/project\0X:\\Dev\\Kit\0";
    char ToLinux[] = "X:\\Dev\\Kit\\bin;X:\\Dev\\Kits;Z:\\ignored";
    char ToWindows[] = "/tools/bin:/project/a:/unknown";
    char List[] = "a::b";
    Check(LxMapList(Map, sizeof(Map), ToLinux, Maps, sizeof(Maps)-1, LX_ENV_LIST | LX_ENV_PATH, 1));
    Check(!strcmp(Map, "/project/bin:/tools/Dev/Kits"));
    Check(LxMapList(Map, sizeof(Map), ToWindows, Maps, sizeof(Maps)-1, LX_ENV_LIST | LX_ENV_PATH, 0));
    Check(!strcmp(Map, "X:\\bin;X:\\Dev\\Kit\\a"));
    Check(LxMapList(Map, sizeof(Map), List, Maps, 0, LX_ENV_LIST, 0) && !strcmp(Map, "a;;b"));
    Check(!LxMapValue(Map, sizeof(Map), "/toolsmith", Maps, sizeof(Maps)-1, 0));
    Check(!LxMapValue(Map, sizeof(Map), "/tools", Maps, sizeof(Maps)-2, 0));
    Check(!LxMapValue(Map, 5, "X:\\Dev\\Kit", Maps, sizeof(Maps)-1, 1));
    Check(LxMapValue(Map, sizeof(Map), "/a", "/\0X:\0", 5, 0) && !strcmp(Map, "X:\\a"));
    Check(LxMapValue(Map, sizeof(Map), "X:\\a", "/\0X:\0", 5, 1) && !strcmp(Map, "/a"));
    Check(LxConfig(Conf, 3) == 2);
    Check(LxConfig(Bad, 3) == 0);
    Check(LxConfig(NULL, 1) == 1);
    Check(LxConfig(NULL, 2) == 2);
    Check(LxConfig(NULL, 0) == 0);
    Check(LxEnvFlags("A/plu:B/w:C:D/z", "A", 1, 1) == (LX_ENV_PATH | LX_ENV_LIST | LX_ENV_COPY));
    Check(!LxEnvFlags("A/plu:B/w:C", "A", 1, 0));
    Check(!LxEnvFlags("A/plu:B/w:C", "B", 1, 1));
    Check(LxEnvFlags("A/plu:B/w:C", "B", 1, 0) == LX_ENV_COPY);
    Check(LxEnvFlags("A/plu:B/w:C", "C", 1, 0) == LX_ENV_COPY);
    Check(!LxEnvFlags("A/plu:B/w:C", "c", 1, 0));
    Check(!LxEnvFlags("A/z", "A", 1, 0));
    Check(!LxEnvFlags("AA:B/pl", "A", 1, 0));
    Check(!LxEnvFlags(NULL, "A", 1, 0));
    Check(LxDrivePath(Map, sizeof(Map), "X:\\dir", "bin/a.exe") && !strcmp(Map, "X:\\dir\\bin\\a.exe"));
    Check(LxDrivePath(Map, sizeof(Map), "Y:", "") && !strcmp(Map, "Y:\\"));
    Check(LxDrivePath(Map, sizeof(Map), "X:\\dir", "") && !strcmp(Map, "X:\\dir"));
    Check(!LxDrivePath(Map, 4, "Y:", "long"));
    Check(!LxDrivePath(Map, sizeof(Map), "X:", "..\\a"));
    Check(!LxDrivePath(Map, sizeof(Map), "X:", "../a"));
    Check(!LxDrivePath(Map, sizeof(Map), "X:foo", "a"));
}

static void
Format(void)
{
    static const char *Bad[] = {
        "", ":", ":WSLInterop:M::MZ::/init", ":WSLInterop:M::MZ::/init:PF",
        ":WSLInterop:M::MZ::/init:P:", ":WSLInterop:M::MZ::/init:PP",
        ":WSLInterop:M::MZ::/other:P", ":x/y:M::MZ::/init:P", ":WSLInterop:M:1:MZ::/init:P",
        ":WSLInterop:M::\\x4gZ::/init:P", ":WSLInterop:M::MZ:x:/init:P",
        ":WSLInterop:M::X::/init:P", ":WSLInterop:E::exe::/init:P"
    };
    LX_FORMAT F = {0};
    unsigned i;
    char Encoded[] = "!WSLInterop!M!0!\\x4d\\x5a!!/init!P\n";
    for (i = 0; i < sizeof(Bad) / sizeof(*Bad); i++)
        Check(!LxRegister(&F, Bad[i], strlen(Bad[i])));
    Check(!LxRegister(&F, Encoded, sizeof(Encoded)));
    Check(!LxMatch(&F, "MZ", 2));
    Check(LxRegister(&F, Encoded, sizeof(Encoded) - 1));
    Check(!LxRegister(&F, Encoded, sizeof(Encoded) - 1));
    Check(LxMatch(&F, "MZ", 2));
    Check(!LxMatch(&F, "MZ", 1));
    Check(!LxMatch(&F, "XY", 2));
    Check(LxControl(&F, 0, "0\n", 2) && !LxMatch(&F, "MZ", 2));
    Check(LxControl(&F, 1, "0", 1) && LxControl(&F, 0, "1", 1) && !LxMatch(&F, "MZ", 2));
    Check(!LxControl(&F, 1, "1\0", 2));
    Check(LxControl(&F, 1, "1", 1) && LxMatch(&F, "MZ", 2));
    Check(LxControl(&F, 0, "-1", 2) && !LxMatch(&F, "MZ", 2));
    Check(!LxControl(&F, 0, "1", 1));
    Check(LxRegister(&F, LX_REGISTRATION, sizeof(LX_REGISTRATION) - 1));
    Check(LxControl(&F, 1, "-1\n", 3) && !F.Registered);
}

static void
Transactions(void)
{
    static const char Server[] = "WSL_INTEROP=/run/WSL/1_interop";
    LX_QUEUE A = {0}, B = {0};
    unsigned i, Stage;
    unsigned long long Ids[LX_SLOTS], Next;
    Check(LxArgPrefix("/dir/p", "/dir/p") == 5);
    Check(!LxArgPrefix("/dir/p", "alias/p"));
    Check(!LxArgPrefix("/dir/p", "p"));
    Check(!LxArgPrefix("p", "p"));
    Check(!LxArgPrefix("p", ""));
    Check(LxPacked("a\0b\0", 4, 2));
    Check(!LxPacked("a\0b", 3, 2));
    Check(!LxPacked("a\0b\0", 4, 1));
    Check(!LxPacked("a\0", 2, ~0u));
    Check(!LxPacked(NULL, 12, 1));
    Check(!LxPacked(NULL, 0, 1));
    Check(!LxPacked("a", LX_PACKET_LIMIT + 1, 1));
    Check(!LxPacked("a", LX_VECTOR_LIMIT + 1, LX_VECTOR_LIMIT + 1));
    Check(!LxStringsValid("abc", 3, 0));
    Check(LxPacked(NULL, 0, 0));
    Check(LxField(128, 8, 6, 14));
    Check(!LxField(128, 9, 6, 14));
    Check(!LxField(128, 8, 6, 13));
    Check(!LxField(128, 8, ~0u, 7));
    Check(!LxField(128, 8, 125, 133));
    Check(!LxRange(128, 120, ~0u));
    Check(!LxRange(128, ~0u, 1));
    Check(LxRange(128, 127, 1));
    Check(!LxReserve(&A));
    Check(LxServerPath("WSL_INTEROP=/run/WSL/1_interop\0", sizeof("WSL_INTEROP=/run/WSL/1_interop"), Server));
    Check(LxServerPath("A=1\0", 4, Server));
    Check(!LxServerPath("A=1\0WSL_INTEROP=/tmp/test\0", sizeof("A=1\0WSL_INTEROP=/tmp/test"), Server));
    Check(!LxServerPath("WSL_INTEROP=/run/WSL/2_interop\0", sizeof("WSL_INTEROP=/run/WSL/2_interop"), Server));
    Check(!LxServerPath("WSL_INTEROP=/run/WSL/1_interop\0WSL_INTEROP=a\0", sizeof("WSL_INTEROP=/run/WSL/1_interop\0WSL_INTEROP=a"), Server));
    A.Connected = B.Connected = 1;
    for (i = 0; i < LX_SLOTS; i++)
    {
        Ids[i] = LxReserve(&A);
        Check(Ids[i] != 0);
    }
    Check(!LxReserve(&A));
    Check(!LxAdvance(&B, Ids[0], LxQueued, LxTaken));
    Check(!LxAdvance(&A, Ids[0], LxTaken, LxRunning));
    Check(LxAdvance(&A, Ids[0], LxQueued, LxFreeSlot));
    Next = LxReserve(&A);
    Check(Next && Next != Ids[0]);
    Check(!LxAdvance(&A, Ids[0], LxQueued, LxTaken));
    for (Stage = LxQueued; Stage <= LxRunning; Stage++)
    {
        Next = LxReserve(&B);
        Check(Next != 0);
        for (i = LxQueued; i < Stage; i++)
            Check(LxAdvance(&B, Next, i, i + 1));
        LxDisconnect(&B);
        Check(!LxReserve(&B));
        Check(!LxAdvance(&B, Next, Stage, Stage + 1));
        Check(LxAdvance(&B, Next, LxLost, LxFreeSlot));
        B.Connected = 1;
    }
    for (Stage = LxQueued; Stage <= LxFinished; Stage++)
    {
        Next = LxReserve(&B);
        Check(Next != 0);
        for (i = LxQueued; i < Stage; i++)
            Check(LxAdvance(&B, Next, i, i + 1));
        Check(LxAdvance(&B, Next, Stage, LxFreeSlot));
        Check(!LxAdvance(&B, Next, Stage, Stage + 1));
    }
    B.Sequence = A.Sequence;
    Check(LxAdvance(&A, A.Id[0], LxQueued, LxFreeSlot));
    Next = LxReserve(&A);
    Check(Next == LxReserve(&B));
    Check(LxAdvance(&B, Next, LxQueued, LxTaken));
    Check(A.State[0] == LxQueued);
    Check(LxAdvance(&B, Next, LxTaken, LxRunning));
    Check(LxAdvance(&B, Next, LxRunning, LxFinished));
    LxDisconnect(&B);
    Check(B.State[0] == LxFinished && A.State[0] == LxQueued);
    Check(LxAdvance(&B, Next, LxFinished, LxFreeSlot));
    LxDisconnect(&A);
    for (i = 0; i < LX_SLOTS; i++)
        Check(LxAdvance(&A, A.Id[i], LxLost, LxFreeSlot));
    A.Connected = 1;
    A.Sequence = ~0ULL;
    Check(!LxReserve(&A));
    Check(!LxAdvance(&A, 0, LxFreeSlot, LxQueued));
    Check(LxAllowed(1, 1, 1, 1, 0, 0));
    for (i = 0; i < 6; i++)
        Check(!LxAllowed(i != 0, i != 1, i != 2, i != 3, i == 4, i == 5));
}

static BOOLEAN FailAllocation;

PVOID
LxAlloc(SIZE_T Size)
{
    return FailAllocation ? NULL : calloc(1, Size);
}

static void
Environment(void)
{
    LX_BROKER_SESSION Session = {2, "WSL_INTEROP=/run/WSL/2_interop"};
    LX_EXEC_REQUEST Request = {0};
    UCHAR Input[] = "A=x\0WSL_INTEROP=other\0B=y\0WSL_INTEROP=";
    char Expected[] = "A=x\0B=y\0WSL_INTEROP=/run/WSL/2_interop";

    Request.EnvLength = sizeof(Input);
    Request.EnvCount = 4;
    FailAllocation = TRUE;
    Check(LxCaptureEnvironment(&Request, Input, &Session) == STATUS_INSUFFICIENT_RESOURCES);
    Check(!Request.Env && Request.EnvCount == 4 && Request.EnvLength == sizeof(Input));
    FailAllocation = FALSE;
    Check(LxCaptureEnvironment(&Request, Input, &Session) == STATUS_SUCCESS);
    Check(Request.EnvLength == sizeof(Expected) && Request.EnvCount == 3);
    Check(Request.Env && Request.EnvLength == sizeof(Expected) && !memcmp(Request.Env, Expected, sizeof(Expected)));
    Check(Request.Env && LxServerPath(Request.Env, Request.EnvLength, Session.Name));
    Check(Request.Env && !LxServerPath(Request.Env, Request.EnvLength, "WSL_INTEROP=/run/WSL/1_interop"));
    free(Request.Env);
    memset(&Request, 0, sizeof(Request));
    Check(LxCaptureEnvironment(&Request, NULL, &Session) == STATUS_SUCCESS);
    Check(Request.Env && Request.EnvCount == 1 && !strcmp(Request.Env, Session.Name));
    free(Request.Env);
}

static void
Mounts(void)
{
    LX_INSTANCE Instance = {0};
    LX_NS Ns = {0};
    LX_MOUNT Drive = {0};
    PCSTR Relative = "old";

    Instance.Lock.Owner = KeGetCurrentThread();
    Ns.Instance = &Instance;
    InitializeListHead(&Ns.Mnt.Mounts);
    Check(!LxMountFindLocked(&Ns, "/mnt/c", &Relative));
    Check(!Relative);
    Drive.Target = "/mnt/c";
    InsertTailList(&Ns.Mnt.Mounts, &Drive.Link);
    Check(LxMountFindLocked(&Ns, "/mnt/c/windows", &Relative) == &Drive);
    Check(Relative && !strcmp(Relative, "windows"));
    Check(!LxMountFindLocked(&Ns, "/mnt/copy", &Relative));
    Check(!Relative);
    Check(LxMountFindLocked(&Ns, "/mnt/c", NULL) == &Drive);
}

static void
Routing(void)
{
    LX_INSTANCE One = {0}, Two = {0};
    LX_ENDPOINT A = {0}, B = {0}, C = {0};

    LxBrokerLock.Owner = KeGetCurrentThread();
    InitializeListHead(&One.Brokers);
    InitializeListHead(&Two.Brokers);
    A.Instance = B.Instance = &One;
    C.Instance = &Two;
    A.Session.Id = C.Session.Id = 1;
    B.Session.Id = 2;
    A.Queue.Connected = B.Queue.Connected = C.Queue.Connected = 1;
    InsertTailList(&One.Brokers, &A.Link);
    InsertTailList(&One.Brokers, &B.Link);
    InsertTailList(&Two.Brokers, &C.Link);
    Check(!LxFindBrokerLocked(&One, 0));
    Check(LxFindBrokerLocked(&One, 1) == &A);
    Check(LxFindBrokerLocked(&One, 2) == &B);
    Check(LxFindBrokerLocked(&Two, 1) == &C);
    Check(!LxFindBrokerLocked(&Two, 2));
    RemoveEntryList(&A.Link);
    LxDisconnect(&A.Queue);
    Check(!LxFindBrokerLocked(&One, 1));
    Check(LxFindBrokerLocked(&One, 2) == &B);
    Check(LxFindBrokerLocked(&Two, 1) == &C);
    LxBrokerLock.Owner = NULL;
}

static void
Owners(void)
{
    LX_OWNER Normal = {0}, Admin, Other;
    Normal.Sid[0] = 1;
    Normal.Logon.LowPart = 2;
    Normal.Session = 3;
    Normal.Integrity = SECURITY_MANDATORY_MEDIUM_RID;
    Normal.Token.LowPart = 4;
    Admin = Normal;
    Admin.Integrity = SECURITY_MANDATORY_HIGH_RID;
    Admin.Elevated = TRUE;
    Admin.Token.LowPart++;

    Check(LxSameOwner(&Normal, &Normal, TRUE));
    Check(LxSameOwner(&Admin, &Admin, TRUE));
    Check(LxSameOwner(&Normal, &Admin, FALSE));
    Check(LxSameOwner(&Admin, &Normal, FALSE));
    Check(!LxSameOwner(&Normal, &Admin, TRUE));
    Check(!LxSameOwner(&Admin, &Normal, TRUE));
    Other = Normal;
    Other.Elevated = TRUE;
    Check(!LxSameOwner(&Normal, &Other, TRUE));
    Check(!LxSameOwner(&Other, &Normal, TRUE));
    Other = Normal;
    Other.Integrity++;
    Check(!LxSameOwner(&Normal, &Other, TRUE));
    Other = Normal;
    Other.Token.HighPart++;
    Check(!LxSameOwner(&Normal, &Other, TRUE));
    Other = Normal;
    Other.Restricted = 1;
    Check(!LxSameOwner(&Normal, &Other, TRUE));
    Check(LxSameOwner(&Other, &Other, TRUE));
    Check(LxSameOwner(&Other, &Admin, FALSE));
    Check(LxSameOwner(&Admin, &Other, FALSE));
    Other = Admin;
    Other.System = TRUE;
    Check(!LxSameOwner(&Other, &Other, TRUE));
    Check(!LxSameOwner(&Admin, &Other, FALSE));
    for (unsigned i = 0; i < 3; i++)
    {
        Other = Normal;
        if (!i)
            Other.Logon.HighPart++;
        if (i == 1)
            Other.Sid[0]++;
        if (i == 2)
            Other.Session++;
        Check(!LxSameOwner(&Other, &Normal, TRUE));
        Check(!LxSameOwner(&Other, &Normal, FALSE));
        Check(!LxSameOwner(&Normal, &Other, FALSE));
    }
}

int
main(void)
{
    Quoting();
    Configuration();
    Format();
    Owners();
    Routing();
    Environment();
    Mounts();
    Transactions();
    printf("lxcore.interop %u checks / %u failures\n", Checks, Failures);
    return Failures != 0;
}
