/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The account the SMB client logs on with, and the answer to its caller when the server refuses it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#include <strings.h>
#define _stricmp strcasecmp
#include "base/services/smbc/link.c"
#include "base/services/smbc/logon.c"
#include "base/services/smbc/creds.c"
#include <hostcheck.h>

#define OK        SMBC_STATUS_SUCCESS
#define IDLE_MS   10000
#define REFUSED   SMBC_STATUS_LOGON_FAILURE
#define WRONG     SMBC_STATUS_WRONG_PASSWORD
#define GUEST     SMBC_STATUS_GUEST_BLOCKED

static SMBC_SESSION Session, Scratch;
static ULONG Scratches;
static SMBC_POLICY Policy;
static ULONGLONG Clock;
static ULONG Attempts, Drops;
static CHAR Sent[128];
static BOOL SentSign, Mapped;
/* the server: the password of each user, and whether everybody else is its guest */
static BOOL ServerGuest;
static NTSTATUS Network;
static const char *SavedUser, *SavedPassword;

VOID SmbcLog(const char *Format, ...) { }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
static BOOL Busy;
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { Lock->RecursionCount++; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(Lock->RecursionCount-- == 1); }
BOOL WINAPI TryEnterCriticalSection(LPCRITICAL_SECTION Lock) { Lock->RecursionCount += !Busy; return !Busy; }
LPWSTR WINAPI lstrcpynW(LPWSTR To, LPCWSTR From, int Chars) { wcsncpy(To, From, Chars); To[Chars - 1] = 0; return To; }

int WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWCH Wide, int Chars, LPSTR Text, int Size, LPCCH Default,
                               LPBOOL Used)
{
    int i, Length = Chars < 0 ? (int)wcslen(Wide) + 1 : Chars;

    if (Length > Size)
        return 0;
    for (i = 0; i < Length; i++)
        Text[i] = (char)Wide[i];
    return Length;
}

BOOL SmbcResolveServer(const WCHAR *Name, PSTR Host, ULONG Size) { return snprintf(Host, Size, "nas") > 0; }
BOOL SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Source, const WCHAR *Comment) { return TRUE; }
static PCSTR MovedTo;
static CHAR Tried[128];
static DWORD Reaching;
static BOOL GuestPolicy;
BOOL SmbcCallOver(VOID) { return FALSE; }
BOOL SmbcResolveMoved(const WCHAR *Name, PCSTR Tried, PSTR Host, ULONG Size)
{
    HOST_CHECK(strcmp(Tried, "nas") == 0);
    return MovedTo != NULL && snprintf(Host, Size, "%s", MovedTo) > 0;
}
VOID SmbcConnectionPeer(PSMBC_SESSION Of, PWSTR Address, ULONG Chars) { Address[0] = 0; }
VOID SmbcPolicyLoad(PCWSTR Server, PSMBC_POLICY Out) { *Out = Policy; }
BOOL SmbcMappingsUseServer(PCWSTR Server, const LUID *LogonId) { return Mapped; }
static BOOL SignedOut, Unlisted;
BOOL SmbcStoreLogonEnded(const LUID *LogonId) { HOST_CHECK(LogonId == &Session.LogonId); return SignedOut; }
VOID SmbcMappingsTend(VOID) { if (SignedOut) Mapped = FALSE; }
VOID SmbcSessionUnlist(PSMBC_SESSION Of) { HOST_CHECK(Of == &Session && Of->Lock.RecursionCount == 0); Unlisted = TRUE; }
PSMBC_SESSION SmbcSessionAcquire(PCWSTR Server, const LUID *LogonId) { return &Session; }
VOID SmbcSessionRelease(PSMBC_SESSION Of) { Scratches -= Of == &Scratch; }

PSMBC_SESSION SmbcSessionCreate(PCWSTR Server, const LUID *LogonId)
{
    memset(&Scratch, 0, sizeof(Scratch));
    wcscpy(Scratch.Server, Server);
    Scratches++;
    return &Scratch;
}

ULONG SmbcSessionsSnapshot(PSMBC_SESSION **Sessions)
{
    *Sessions = malloc(sizeof(**Sessions));
    **Sessions = &Session;
    return 1;
}

static VOID Narrow(PCWSTR Text, char *Out) { WideCharToMultiByte(CP_UTF8, 0, Text, -1, Out, 256, NULL, NULL); }

BOOL SmbcStoreSetRecord(PCWSTR Server, PCWSTR User, PCWSTR Password, int PasswordChars, SMBC_CRED_RECORD *Record)
{
    char Name[256];

    memset(Record, 0, sizeof(*Record));
    Narrow(Server, Record->Server);
    Narrow(User, Name);
    Narrow(Password, (char *)Record->Password);
    return SmbcCredSetAccount(Record, Name);
}

BOOL SmbcStoreOwnAccount(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record)
{
    memset(Record, 0, sizeof(*Record));
    strcpy(Record->User, "me");
    return TRUE;
}

BOOL SmbcStoreFind(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record)
{
    if (SavedUser == NULL)
        return FALSE;
    memset(Record, 0, sizeof(*Record));
    strcpy(Record->User, SavedUser);
    strcpy((char *)Record->Password, SavedPassword);
    return TRUE;
}

VOID SmbcConnectionDrop(PSMBC_SESSION Of, const char *Why)
{
    Drops += Of->Connected;
    Of->Connected = FALSE;
}

/* a connection that was silent: the server answers, has forgotten it, or says nothing */
static NTSTATUS Awake;
/* what the old address of a server that moved gives, and after how long */
static NTSTATUS Away;
static ULONG Silence;
/* a computer is there, and what it says when it is asked again */
static BOOL There;
static NTSTATUS Again;
#define SWITCHED_OFF 0xFFFFFFFF
static BOOL Forgotten;
NTSTATUS SmbcConnectionAwake(PSMBC_SESSION Of, DWORD WaitMs)
{
    if (Forgotten)
        SmbcConnectionDrop(Of, "the server has forgotten it");
    Forgotten = FALSE;
    return Awake;
}

NTSTATUS SmbcConnectionOpen(PSMBC_SESSION Of, PCSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, DWORD WaitMs,
                            DWORD ReachMs)
{
    NTSTATUS Answer = Away;
    BOOL Known = strcmp(Account->User, "nas") == 0 || strcmp(Account->User, "other") == 0;

    /* who only checks an account keeps nobody from the files of the server */
    HOST_CHECK(Of == &Session || Session.Lock.RecursionCount == 0);
    Attempts++;
    SentSign = Sign;
    Reaching = ReachMs;
    snprintf(Tried + strlen(Tried), sizeof(Tried) - strlen(Tried), "%s %u;", Target, (unsigned)WaitMs);
    if (MovedTo != NULL && strcmp(Target, MovedTo) != 0)
    {
        /* as SmbcContextWait: nobody waits longer than this for an address */
        Clock += Silence != SWITCHED_OFF ? Silence : min(WaitMs, min(ReachMs, 21000));
        if (There)
            Of->Reached = TRUE;
        if (Again != OK)
        {
            Away = Again;
            There = FALSE;
        }
        if (Answer != OK)
            return Answer;
    }
    snprintf(Sent, sizeof(Sent), "%s:%s", Account->User, (const char *)Account->Password);
    if (Network != OK)
        return Network;
    Of->Guest = FALSE;
    if (Known && strcmp((const char *)Account->Password, "right") != 0)
        return REFUSED;
    if (!Known && !ServerGuest)
        return REFUSED;
    if (!Known && Sign)
        return GUEST;
    Of->Guest = !Known;
    Of->Connected = TRUE;
    return OK;
}

static PCWSTR UsedShare;
BOOL SmbcShareWasUsed(PSMBC_SESSION Of, PCWSTR Share)
{
    HOST_CHECK(Of == &Session);
    return UsedShare != NULL && _wcsicmp(Share, UsedShare) == 0;
}

static VOID Reset(VOID)
{
    UsedShare = NULL;
    memset(&Session, 0, sizeof(Session));
    wcscpy(Session.Server, L"NAS");
    Policy.Sign = TRUE;
    Policy.Guest = Policy.GuestUnsigned = GuestPolicy;
    Clock += 1000000;
    Attempts = Drops = 0;
    ServerGuest = Mapped = FALSE;
    Network = OK;
    SavedUser = NULL;
    Sent[0] = 0;
}

static NTSTATUS Open(VOID) { return SmbcLinkConnect(&Session, NULL, 1000); }

static NTSTATUS LogOnTo(PCWSTR Target, PCWSTR User, PCWSTR Password)
{
    WCHAR Text[1024];
    LUID LogonId = { 1, 0 };

    HOST_CHECK(SmbcLogonEncode(Target, User, Password, Text, ARRAYSIZE(Text)) == wcslen(Text) + 1);
    return SmbcLogonCommand(&LogonId, Text);
}

static NTSTATUS LogOn(PCWSTR User, PCWSTR Password) { return LogOnTo(L"NAS\\data", User, Password); }

static NTSTATUS CheckAccount(PCWSTR User, PCWSTR Password)
{
    WCHAR Text[1024];
    LUID LogonId = { 1, 0 };
    NTSTATUS Status;

    HOST_CHECK(SmbcLogonEncodeCommand(SMBC_LOGON_CHECK_COMMAND, L"NAS", User, Password, Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonIsCommand(Text));
    Status = SmbcLogonCommand(&LogonId, Text);
    HOST_CHECK(Scratches == 0 && !Scratch.Connected);
    return Status;
}

#define EXPECT(Call, Status, Count, Account) do { \
    NTSTATUS Got = (Call); \
    HOST_CHECK_MSG(Got == (NTSTATUS)(Status), "%s returned %08X", #Call, (unsigned)Got); \
    HOST_CHECK_MSG(Attempts == (Count), "%s: %u logons in all", #Call, (unsigned)Attempts); \
    HOST_CHECK_MSG(strcmp(Sent, Account) == 0, "%s: sent %s", #Call, Sent); \
} while (0)

static VOID Codec(VOID)
{
    static const PCWSTR Bad[] =
    {
        L"LOGON|", L"LOGON||-|-|", L"LOGON|NAS", L"LOGON|NAS|-", L"LOGON|NAS|-|-", L"LOGON|NAS|1|-|", L"LOGON|NAS|1|1|a",
        L"LOGON|NAS|1|1|abc", L"LOGON|NAS|-1|-|", L"LOGON|NAS|x|-|", L"LOGON|NAS|||", L"LOGON|NAS|4294967297|-|a",
        L"LOGON|NAS|514|-|", L"MAP|NAS|-|-|", L"LOGON|\\data|-|-|", L"LOGON|NAS\\|-|-|",
    };
    WCHAR Text[1024], Long[600];
    SMBC_LOGON Logon;
    ULONG i;

    HOST_CHECK(SmbcLogonEncode(L"NAS", L"WORK|GROUP\\a|b", L"|p|\r\n|", Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonDecode(Text, &Logon) && Logon.HaveUser && Logon.HavePassword);
    HOST_CHECK(!wcscmp(Logon.Server, L"NAS") && !wcscmp(Logon.User, L"WORK|GROUP\\a|b") &&
               !wcscmp(Logon.Password, L"|p|\r\n|"));
    HOST_CHECK(SmbcLogonEncode(L"NAS", L"a", L"", Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonDecode(Text, &Logon) && Logon.HavePassword && Logon.Password[0] == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS", NULL, NULL, Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonDecode(Text, &Logon) && !Logon.HaveUser && !Logon.HavePassword);
    HOST_CHECK(Logon.Share[0] == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS\\data", NULL, L"\\", Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonDecode(Text, &Logon) && !wcscmp(Logon.Server, L"NAS") && !wcscmp(Logon.Share, L"data"));
    HOST_CHECK(!wcscmp(Logon.Password, L"\\"));
    HOST_CHECK(SmbcLogonEncode(L"NAS\\", L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(L"\\data", L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS\\data\\folder", L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    wcscpy(Long, L"NAS\\");
    for (i = 4; i < 84; i++)
        Long[i] = L'x';
    Long[84] = 0;
    HOST_CHECK(SmbcLogonEncode(Long, L"a", L"b", Text, ARRAYSIZE(Text)) != 0);
    HOST_CHECK(SmbcLogonDecode(Text, &Logon) && wcslen(Logon.Share) == 80);
    Text[90] = L'x';
    HOST_CHECK(!SmbcLogonDecode(Text, &Logon));
    wcscat(Long, L"x");
    HOST_CHECK(SmbcLogonEncode(Long, L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    for (i = 0; i < ARRAYSIZE(Bad); i++)
        HOST_CHECK_MSG(!SmbcLogonDecode(Bad[i], &Logon), "command %u was taken", (unsigned)i);
    for (i = 0; i < 599; i++)
        Long[i] = L'x';
    Long[599] = 0;
    HOST_CHECK(SmbcLogonEncode(L"NAS", Long, L"", Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS", L"a", Long, Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(Long, L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS|x", L"a", L"b", Text, ARRAYSIZE(Text)) == 0);
    HOST_CHECK(SmbcLogonEncode(L"NAS", L"a", L"b", Text, 14) == 0);
}

static BOOL Knows(const char *Password)
{
    ULONG i;

    for (i = 0; i + strlen(Password) <= sizeof(Session); i++)
        if (memcmp((const char *)&Session + i, Password, strlen(Password)) == 0)
            return TRUE;
    return FALSE;
}

/* the password of a user leaves the memory of the service with the user */
static VOID TestSignOut(VOID)
{
    LUID LogonId = { 1, 0 };
    SMBC_CRED_RECORD Account;

    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Mapped = TRUE;
    Session.Connected = FALSE;
    Clock += 3600000;
    SmbcLogonTend();
    HOST_CHECK(Knows("right") && !Unlisted);
    SignedOut = TRUE;
    Busy = TRUE;
    SmbcLogonTend();
    HOST_CHECK(Knows("right") && !Unlisted);
    Busy = FALSE;
    SmbcLogonTend();
    HOST_CHECK(!Knows("right") && Unlisted);
    SignedOut = Unlisted = FALSE;

    /* an account that was refused, and one that came with a link */
    Reset();
    SavedUser = "nas";
    SavedPassword = "mistyped";
    EXPECT(Open(), REFUSED, 1, "nas:mistyped");
    SmbcStoreSetRecord(L"FIRST", L"nas", L"borrowed", 8, &Account);
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    SmbcLogonTend();
    HOST_CHECK(Knows("mistyped") && Knows("borrowed") && !Unlisted);
    Clock += SMBC_REFUSED_MS;
    SmbcLogonTend();
    HOST_CHECK(!Knows("mistyped") && !Knows("borrowed") && Unlisted);
    Unlisted = FALSE;

    /* what is in use stays */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Session.OpenCount = 1;
    Clock += 3600000;
    SmbcLogonTend();
    HOST_CHECK(Session.Connected && Knows("right") && !Unlisted);

    /* a wait without an end on a server that is gone */
    Forgotten = TRUE;
    Session.Commands = Session.Watches = 1;
    SmbcLogonTend();
    HOST_CHECK_MSG(!Session.Connected, "nobody notices that the server is gone");
    Session.Commands = Session.Watches = 0;
    Forgotten = FALSE;
    Session.OpenCount = 0;
}

static NTSTATUS OpenMoved(NTSTATUS Status, BOOL Reached, ULONG Silent, DWORD WaitMs)
{
    Reset();
    SavedUser = "nas";
    SavedPassword = "right";
    MovedTo = "10.0.0.2";
    Away = Status;
    There = Reached;
    Silence = Silent;
    Tried[0] = 0;
    Status = SmbcLinkConnect(&Session, NULL, WaitMs);
    MovedTo = NULL;
    There = FALSE;
    Silence = 0;
    return Status;
}

/* the account goes to the announced address only when no computer took the connection at the known one */
static VOID TestAnswered(VOID)
{
    static const NTSTATUS Unreached[] =
    {
        SMBC_STATUS_IO_TIMEOUT, SMBC_STATUS_CONNECTION_REFUSED, SMBC_STATUS_NETWORK_UNREACHABLE, SMBC_STATUS_BAD_NETWORK_PATH,
    };
    static const NTSTATUS Others[] =
    {
        SMBC_STATUS_CONNECTION_DISCONNECTED, SMBC_STATUS_ACCESS_DENIED, SMBC_STATUS_INSUFFICIENT_RESOURCES,
        SMBC_STATUS_INVALID_PARAMETER, SMBC_STATUS_INVALID_NETWORK_RESPONSE, SMBC_STATUS_GUEST_BLOCKED, REFUSED,
        (NTSTATUS)0xC00000BB /* STATUS_NOT_SUPPORTED: no dialect in common */,
        (NTSTATUS)0xC00000D0 /* STATUS_REQUEST_NOT_ACCEPTED: too many users */,
        (NTSTATUS)0xC000005E /* STATUS_NO_LOGON_SERVERS */, (NTSTATUS)0xC000A000 /* STATUS_INVALID_SIGNATURE */,
        (NTSTATUS)0xC0000203 /* STATUS_USER_SESSION_DELETED */, (NTSTATUS)0xC0000001 /* STATUS_UNSUCCESSFUL */,
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Unreached); i++)
    {
        HOST_CHECK(OpenMoved(Unreached[i], FALSE, 0, 1000) == OK);
        HOST_CHECK_MSG(strcmp(Tried, "nas 1000;10.0.0.2 1000;") == 0, "%08X: %s", (unsigned)Unreached[i], Tried);
        HOST_CHECK(OpenMoved(Unreached[i], TRUE, 0, 1000) != OK);
        HOST_CHECK_MSG(strcmp(Tried, "nas 1000;") == 0, "%08X from a server: %s", (unsigned)Unreached[i], Tried);
    }
    for (i = 0; i < ARRAYSIZE(Others) * 2; i++)
    {
        HOST_CHECK(OpenMoved(Others[i / 2], i % 2, 0, 1000) != OK);
        HOST_CHECK_MSG(strcmp(Tried, "nas 1000;") == 0, "%08X, reached %u: %s", (unsigned)Others[i / 2], (unsigned)i % 2, Tried);
    }

    /* the server that took the user as a guest is gone when it is asked without signing */
    Again = SMBC_STATUS_CONNECTION_REFUSED;
    Policy.Guest = Policy.GuestUnsigned = GuestPolicy = TRUE;
    HOST_CHECK(OpenMoved(GUEST, TRUE, 0, 1000) != OK);
    HOST_CHECK_MSG(strcmp(Tried, "nas 1000;nas 1000;") == 0, "%s", Tried);
    Again = OK;
    GuestPolicy = FALSE;
    /* what the last logon found is not held against the next one */
    Session.Reached = TRUE;
    Session.RetryAt = 0;
    Session.Connected = Session.HaveCred = FALSE;
    MovedTo = "10.0.0.2";
    Away = SMBC_STATUS_CONNECTION_REFUSED;
    Tried[0] = 0;
    SavedUser = "nas";
    HOST_CHECK(SmbcLinkConnect(&Session, NULL, 1000) == OK);
    HOST_CHECK_MSG(strcmp(Tried, "nas 1000;10.0.0.2 1000;") == 0, "%s", Tried);
    MovedTo = NULL;
}

/* a computer that is switched off says nothing: the announced address has its turn, in the same time */
static VOID TestSwitchedOff(VOID)
{
    static const struct { DWORD WaitMs; PCSTR Tried; ULONG Lasted; } Cases[] =
    {
        { 2000, "nas 2000;10.0.0.2 1000;", 1000 },
        { 10000, "nas 10000;10.0.0.2 5000;", 5000 },
        { 30000, "nas 30000;10.0.0.2 15000;", 15000 },
        { 60000, "nas 60000;10.0.0.2 39000;", 21000 },
    };
    ULONGLONG Started;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Started = Clock + 1000000;
        HOST_CHECK(OpenMoved(SMBC_STATUS_IO_TIMEOUT, FALSE, SWITCHED_OFF, Cases[i].WaitMs) == OK);
        HOST_CHECK_MSG(strcmp(Tried, Cases[i].Tried) == 0, "%u ms: %s", (unsigned)Cases[i].WaitMs, Tried);
        HOST_CHECK_MSG(Clock - Started == Cases[i].Lasted, "%u ms: %u", (unsigned)Cases[i].WaitMs, (unsigned)(Clock - Started));
    }

    /* without another address it gets the whole time */
    Reset();
    Reaching = 0;
    Network = SMBC_STATUS_IO_TIMEOUT;
    HOST_CHECK(SmbcLinkConnect(&Session, NULL, 30000) == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH);
    HOST_CHECK_MSG(Reaching == 30000 && Attempts == 1, "%u ms, %u", (unsigned)Reaching, (unsigned)Attempts);
    Network = OK;
}

/* the server is not where it was: only somebody who cannot be reached there is looked for somewhere else */
static VOID TestMoved(VOID)
{
    static const struct { NTSTATUS Away; ULONG Silence; PCSTR Password, Tried; NTSTATUS Status; } Cases[] =
    {
        { SMBC_STATUS_BAD_NETWORK_PATH, 0, "right", "nas 1000;10.0.0.2 1000;", OK },
        { SMBC_STATUS_BAD_NETWORK_PATH, 400, "right", "nas 1000;10.0.0.2 600;", OK },
        { SMBC_STATUS_BAD_NETWORK_PATH, 400, "wrong", "nas 1000;10.0.0.2 600;", REFUSED },
        { SMBC_STATUS_BAD_NETWORK_PATH, 1000, "right", "nas 1000;", SMBC_STATUS_BAD_NETWORK_PATH },
        { REFUSED, 0, "right", "nas 1000;", REFUSED },
        { OK, 0, "right", "nas 1000;", OK },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Reset();
        SavedUser = "nas";
        SavedPassword = Cases[i].Password;
        MovedTo = "10.0.0.2";
        Away = Cases[i].Away;
        Silence = Cases[i].Silence;
        Tried[0] = 0;
        HOST_CHECK(Open() == Cases[i].Status);
        HOST_CHECK_MSG(strcmp(Tried, Cases[i].Tried) == 0, "case %u: %s", (unsigned)i, Tried);
    }
    MovedTo = NULL;
    TestAnswered();
    TestSwitchedOff();
    Reset();
    Network = SMBC_STATUS_BAD_NETWORK_PATH;
    EXPECT(Open(), SMBC_STATUS_BAD_NETWORK_PATH, 1, "me:");
    Network = OK;
}

int main(void)
{
    LUID LogonId = { 1, 0 };
    SMBC_CRED_RECORD Account;
    SMBC_HELD Held = { 0 };

    Codec();
    TestSignOut();
    TestMoved();

    /* nothing is known about the server: the user's own name, and a refusal is the answer */
    Reset();
    EXPECT(Open(), REFUSED, 1, "me:");
    EXPECT(Open(), REFUSED, 1, "me:");
    Clock += SMBC_REFUSED_MS;
    EXPECT(Open(), REFUSED, 2, "me:");
    EXPECT(LogOn(L"nas", L"wrong"), WRONG, 3, "nas:wrong");
    EXPECT(LogOn(L"nas", L"right"), OK, 4, "nas:right");
    EXPECT(Open(), OK, 4, "nas:right");
    Awake = (NTSTATUS)SMBC_STATUS_IO_TIMEOUT;
    EXPECT(Open(), SMBC_STATUS_BAD_NETWORK_PATH, 4, "nas:right");
    Awake = OK;
    Forgotten = TRUE;
    EXPECT(Open(), OK, 5, "nas:right");
    HOST_CHECK(Drops == 1 && Session.Connected);
    Drops = 0;
    Attempts = 4;

    /* a lost connection comes back with the same account, which another one replaces only when nothing uses it */
    Session.Connected = FALSE;
    EXPECT(Open(), OK, 5, "nas:right");
    Session.Connected = FALSE;
    Mapped = TRUE;
    EXPECT(LogOn(L"other", L"wrong"), SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT, 5, "nas:right");
    EXPECT(Open(), OK, 6, "nas:right");
    Mapped = FALSE;
    EXPECT(LogOn(L"other", L"wrong"), WRONG, 7, "other:wrong");
    HOST_CHECK(Drops == 1);
    Clock += SMBC_REFUSED_MS;
    EXPECT(Open(), REFUSED, 8, "me:");

    /* the saved account comes before the user's own name, and a new saved password is tried at once */
    Reset();
    SavedUser = "nas";
    SavedPassword = "old";
    EXPECT(Open(), REFUSED, 1, "nas:old");
    EXPECT(Open(), REFUSED, 1, "nas:old");
    SavedPassword = "right";
    EXPECT(Open(), OK, 2, "nas:right");

    /* where a link of another server leads, the account of that server is used, unless the user has one there */
    Reset();
    SmbcStoreSetRecord(L"FIRST", L"nas", L"right", 5, &Account);
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    HOST_CHECK(Attempts == 0);
    EXPECT(Open(), OK, 1, "nas:right");
    HOST_CHECK(strcmp(Session.Cred.Server, "NAS") == 0 && Session.Lent.Password[0] == 0);
    Session.Connected = FALSE;
    EXPECT(Open(), OK, 2, "nas:right");
    strcpy(Account.User, "other");
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    Session.Connected = FALSE;
    EXPECT(Open(), OK, 3, "nas:right");
    /* also when the logon that was there is over */
    Clock += IDLE_MS;
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    EXPECT(Open(), OK, 4, "other:right");
    Reset();
    SavedUser = "nas";
    SavedPassword = "right";
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    EXPECT(Open(), OK, 1, "nas:right");
    /* and only for the open that comes from the link, also after the user's own name was refused */
    Reset();
    EXPECT(Open(), REFUSED, 1, "me:");
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    EXPECT(Open(), OK, 2, "other:right");
    Reset();
    SmbcLogonLend(L"NAS", &LogonId, &Account);
    Clock += IDLE_MS;
    EXPECT(Open(), REFUSED, 1, "me:");

    /* a name without a password means the saved one, or a refusal without a word to the server */
    Reset();
    EXPECT(LogOn(L"nas", NULL), WRONG, 0, "");
    SavedUser = "nas";
    SavedPassword = "right";
    EXPECT(LogOn(L"NAS", NULL), WRONG, 1, "NAS:right");
    EXPECT(LogOn(L"nas", NULL), OK, 2, "nas:right");
    EXPECT(LogOn(L"WORKGROUP\\", L"x"), SMBC_STATUS_BAD_USER_NAME, 2, "nas:right");
    EXPECT(LogOn(NULL, NULL), OK, 2, "nas:right");

    /* or the one it is logged on with, as when a remembered drive comes back; no longer than that logon lasts */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    SavedUser = "nas";
    SavedPassword = "old";
    EXPECT(LogOn(L"NAS", NULL), OK, 1, "nas:right");
    Session.Connected = FALSE;
    EXPECT(LogOn(L"nas", NULL), OK, 2, "nas:right");
    SavedUser = NULL;
    Mapped = TRUE;
    EXPECT(LogOn(L"other", NULL), WRONG, 2, "nas:right");
    HOST_CHECK(Session.Connected && Drops == 0);
    Mapped = FALSE;
    SmbcLogonArrived(&Session);
    Clock += IDLE_MS;
    EXPECT(LogOn(L"nas", NULL), WRONG, 2, "nas:right");
    HOST_CHECK(!Session.Connected && !Session.HaveCred);

    Reset();
    SavedUser = "nas";
    SavedPassword = "right";
    EXPECT(LogOn(L"nas", NULL), OK, 1, "nas:right");
    Attempts = 2;

    /* one account at a time: another one waits until nothing uses the first */
    EXPECT(LogOn(L"nas", L"right"), OK, 2, "nas:right");
    Session.OpenCount = 1;
    EXPECT(LogOn(L"other", L"right"), SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT, 2, "nas:right");
    EXPECT(LogOn(L"nas", L"wrong"), SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT, 2, "nas:right");
    EXPECT(LogOn(L"nas", L"right"), OK, 2, "nas:right");
    HOST_CHECK(Drops == 0 && Session.Connected);
    Session.OpenCount = 0;
    Mapped = TRUE;
    EXPECT(LogOn(L"other", L"right"), SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT, 2, "nas:right");
    Mapped = FALSE;
    EXPECT(LogOn(L"other", L"right"), OK, 3, "other:right");
    HOST_CHECK(Drops == 1);

    /* once the share was used, a refusal is a failed logon and no wrong password, also after that logon is over */
    Reset();
    EXPECT(LogOn(L"nas", L"wrong"), WRONG, 1, "nas:wrong");
    EXPECT(LogOn(L"nas", L"right"), OK, 2, "nas:right");
    EXPECT(LogOn(L"nas", L"wrong"), WRONG, 3, "nas:wrong");
    EXPECT(LogOn(L"nas", L"right"), OK, 4, "nas:right");
    UsedShare = L"DATA";
    EXPECT(LogOnTo(L"NAS\\other", L"nas", L"wrong"), WRONG, 5, "nas:wrong");
    EXPECT(LogOnTo(L"NAS", L"nas", L"wrong"), REFUSED, 6, "nas:wrong");
    EXPECT(LogOn(L"nas", L"wrong"), REFUSED, 7, "nas:wrong");
    EXPECT(LogOn(L"nas", NULL), REFUSED, 7, "nas:wrong");
    EXPECT(LogOn(L"nas", L"right"), OK, 8, "nas:right");
    SmbcLogonArrived(&Session);
    Clock += 10 * IDLE_MS;
    HOST_CHECK(SmbcLogonExpire(&Session));
    EXPECT(LogOn(L"nas", L"wrong"), REFUSED, 9, "nas:wrong");
    UsedShare = NULL;
    EXPECT(LogOnTo(L"NAS\\ipc$", L"nas", L"wrong"), REFUSED, 10, "nas:wrong");
    EXPECT(LogOnTo(L"NAS", L"nas", L"wrong"), REFUSED, 11, "nas:wrong");

    /* a new password is tried on its own: the connection in use keeps its account, right or wrong */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Session.OpenCount = 1;
    Mapped = TRUE;
    EXPECT(CheckAccount(L"nas", L"wrong"), REFUSED, 2, "nas:wrong");
    EXPECT(CheckAccount(L"other", L"right"), OK, 3, "other:right");
    HOST_CHECK(Session.Connected && Session.HaveCred && strcmp(Session.Cred.User, "nas") == 0);
    HOST_CHECK(Session.RefusedUntil == 0);
    EXPECT(CheckAccount(NULL, NULL), SMBC_STATUS_INVALID_PARAMETER, 3, "other:right");
    Network = SMBC_STATUS_IO_TIMEOUT;
    EXPECT(CheckAccount(L"nas", L"right"), SMBC_STATUS_BAD_NETWORK_PATH, 4, "nas:right");
    HOST_CHECK(Session.Connected);

    /* ten seconds after the last use of the server its account is forgotten */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Clock += IDLE_MS - 1;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    SmbcLogonArrived(&Session);
    Clock++;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Clock += IDLE_MS;
    Mapped = TRUE;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Mapped = FALSE;
    Session.OpenCount = 1;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Session.OpenCount = 0;
    Session.Commands = 1;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Session.Commands = 0;
    /* the server is told that nobody uses a file any more with the account that opened it */
    Session.Held = &Held;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Session.Held = NULL;
    Session.Connected = FALSE;
    Session.Restorer = TRUE;
    EXPECT(Open(), OK, 2, "nas:right");
    Clock += IDLE_MS;
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.Connected);
    Session.Restorer = FALSE;
    Session.Commands = 1;
    Attempts = 1;
    Session.Commands = 0;
    HOST_CHECK(SmbcLogonExpire(&Session) && !Session.Connected && Drops == 1);
    HOST_CHECK(!Session.HaveCred && Session.Cred.User[0] == 0 && Session.Cred.Password[0] == 0);
    EXPECT(Open(), REFUSED, 2, "me:");

    /* the same when the server closed the connection before that */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    SmbcLogonArrived(&Session);
    Session.Connected = FALSE;
    Clock += IDLE_MS - 1;
    EXPECT(Open(), OK, 2, "nas:right");
    Session.Connected = FALSE;
    Clock += IDLE_MS;
    Mapped = TRUE;
    EXPECT(Open(), OK, 3, "nas:right");
    Session.Connected = FALSE;
    Clock += IDLE_MS;
    Mapped = FALSE;
    EXPECT(Open(), REFUSED, 4, "me:");

    /* the open that a logon was made for may wait for the server longer than ten seconds: it finds the account */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Clock += SMB2_RDR_BUDGET_MS;
    SmbcLogonTend();
    HOST_CHECK(!SmbcLogonExpire(&Session) && Session.HaveCred);
    Session.Connected = FALSE;
    EXPECT(Open(), OK, 2, "nas:right");
    SmbcLogonArrived(&Session);
    Clock += IDLE_MS - 1;
    HOST_CHECK(!SmbcLogonExpire(&Session));
    Clock++;
    HOST_CHECK(SmbcLogonExpire(&Session) && !Session.HaveCred);

    /* no open follows a logon for the server or its IPC$, and one that never comes is not awaited forever */
    EXPECT(LogOnTo(L"NAS", L"nas", L"right"), OK, 3, "nas:right");
    Clock += IDLE_MS;
    HOST_CHECK(SmbcLogonExpire(&Session));
    EXPECT(LogOnTo(L"NAS\\ipc$", L"nas", L"right"), OK, 4, "nas:right");
    Clock += IDLE_MS;
    HOST_CHECK(SmbcLogonExpire(&Session));
    EXPECT(LogOn(L"nas", L"right"), OK, 5, "nas:right");
    Clock += SMBC_AWAITED_MS - 1;
    SmbcLogonTend();
    HOST_CHECK(Session.Connected && Session.HaveCred);
    Clock++;
    Unlisted = FALSE;
    SmbcLogonTend();
    HOST_CHECK(!Session.Connected && !Session.HaveCred && Unlisted);
    HOST_CHECK(Session.Cred.User[0] == 0 && Session.Cred.Password[0] == 0 && Session.AwaitedUntil == 0);

    /* nor any longer than usual once its user has signed out */
    Reset();
    EXPECT(LogOn(L"nas", L"right"), OK, 1, "nas:right");
    Clock += IDLE_MS;
    SmbcLogonTend();
    HOST_CHECK(Session.Connected && Session.HaveCred);
    SignedOut = TRUE;
    Unlisted = FALSE;
    SmbcLogonTend();
    HOST_CHECK(!Session.Connected && !Session.HaveCred && Unlisted);
    HOST_CHECK(Session.Cred.User[0] == 0 && Session.Cred.Password[0] == 0 && Session.AwaitedUntil == 0);
    SignedOut = FALSE;
    Attempts = 5;

    /* another account takes the place of one whose open has not come */
    EXPECT(LogOn(L"nas", L"right"), OK, 6, "nas:right");
    EXPECT(LogOn(L"other", L"right"), OK, 7, "other:right");
    SmbcLogonArrived(&Session);
    Clock += IDLE_MS;
    HOST_CHECK(SmbcLogonExpire(&Session));

    /* a server that takes everybody as its guest */
    Reset();
    ServerGuest = TRUE;
    EXPECT(Open(), GUEST, 1, "me:");
    Policy.Sign = FALSE;
    Clock += SMBC_REFUSED_MS;
    EXPECT(Open(), GUEST, 2, "me:");
    HOST_CHECK(!Session.Connected && Drops == 1);
    Policy.Sign = Policy.Guest = TRUE;
    Clock += SMBC_REFUSED_MS;
    EXPECT(Open(), SMBC_STATUS_GUEST_BLOCKED_SIGNING, 3, "me:");
    Policy.GuestUnsigned = TRUE;
    Clock += SMBC_REFUSED_MS;
    EXPECT(Open(), OK, 5, "me:");
    HOST_CHECK(Session.Guest && !SentSign);
    Session.Connected = FALSE;
    EXPECT(LogOn(L"nas", L"right"), OK, 6, "nas:right");
    HOST_CHECK(!Session.Guest && SentSign);

    /* a server out of reach has the one error Windows has, and only a user's new try goes out at once */
    Reset();
    Network = SMBC_STATUS_CONNECTION_REFUSED;
    EXPECT(Open(), SMBC_STATUS_BAD_NETWORK_PATH, 1, "me:");
    EXPECT(Open(), SMBC_STATUS_BAD_NETWORK_PATH, 1, "me:");
    Network = SMBC_STATUS_IO_TIMEOUT;
    EXPECT(LogOn(L"nas", L"right"), SMBC_STATUS_BAD_NETWORK_PATH, 2, "nas:right");
    Network = SMBC_STATUS_NETWORK_UNREACHABLE;
    EXPECT(LogOn(L"nas", L"right"), SMBC_STATUS_BAD_NETWORK_PATH, 3, "nas:right");
    Network = OK;
    EXPECT(LogOn(L"nas", L"right"), OK, 4, "nas:right");
    return HOST_CHECK_DONE();
}
