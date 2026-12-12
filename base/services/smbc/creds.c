/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The credential store: the record, DPAPI, the registry, the prompt and
 *              the CONNECT that uses them (plan A5.2, A5.3, A5.6)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * One record per (server, user) under HKLM\SOFTWARE\LiberNT\SmbClient\Credentials\<server>;
 * the value <user> is the record of creds.h as bytes, protected by CryptProtectData with
 * CRYPTPROTECT_LOCAL_MACHINE. On this tree DPAPI mixes the calling user's name into the key
 * (crypt32/protectdata.c:725), so a blob written by an administrator's command line would never
 * open in the SYSTEM service: the service is the only writer of protected records. The command
 * line (smbc --cred-add, run by an administrator) leaves the record under the .pending key in
 * the clear, under an ACL for SYSTEM and Administrators, and the service commits it (protects
 * and writes the real value, deletes the pending one) at START and before every lookup.
 *
 * The lookup order of a CONNECT (A5.2): a stored record for the server, else the prompt in the
 * caller's interactive session, else guest when the policy allows it (policy.c). A record whose logon
 * refused is quarantined for 15 minutes (Failures, LastFailureTime in the record): no automatic
 * retry with it, but the user may answer the prompt with the right password.
 *
 * The prompt: a SYSTEM service has no desktop, so the engine starts smbcred.exe in the caller's
 * session (WTSQueryUserToken + CreateProcessAsUser, winsta0\default) and reads the answer from
 * a named pipe of its own. The CONNECT budget bounds the wait (SmbcCredPromptWait: what is left of the
 * budget when the prompt starts, less the logon's reserve); a late answer with "remember me" is still stored
 * by a thread that keeps the pipe open, so the next access works without typing again.
 *
 * The first part of this file is plain C and is compiled on the host by hosttests/creds_test.c.
 */
#include <string.h>
#include "creds.h"

/* ---- the record on disk (plain C) -------------------------------------------------------------- */

static void
Put16(unsigned char *To, unsigned long Value)
{
    To[0] = (unsigned char)Value;
    To[1] = (unsigned char)(Value >> 8);
}

static void
Put32(unsigned char *To, unsigned long Value)
{
    To[0] = (unsigned char)Value;
    To[1] = (unsigned char)(Value >> 8);
    To[2] = (unsigned char)(Value >> 16);
    To[3] = (unsigned char)(Value >> 24);
}

static void
Put64(unsigned char *To, unsigned long long Value)
{
    Put32(To, (unsigned long)Value);
    Put32(To + 4, (unsigned long)(Value >> 32));
}

static unsigned long
Get16(const unsigned char *From)
{
    return (unsigned long)From[0] | ((unsigned long)From[1] << 8);
}

static unsigned long
Get32(const unsigned char *From)
{
    return (unsigned long)From[0] | ((unsigned long)From[1] << 8) |
           ((unsigned long)From[2] << 16) | ((unsigned long)From[3] << 24);
}

static unsigned long long
Get64(const unsigned char *From)
{
    return (unsigned long long)Get32(From) | ((unsigned long long)Get32(From + 4) << 32);
}

/* strlen that stops at Limit: Limit + 1 when the string is not terminated within Limit bytes */
static size_t
BoundedLength(const char *Text, size_t Limit)
{
    size_t Length = 0;

    while (Length < Limit && Text[Length] != 0)
        Length++;
    return Text[Length] == 0 ? Length : Limit + 1;
}

size_t
SmbcCredEncodedSize(const SMBC_CRED_RECORD *Record)
{
    size_t Server = BoundedLength(Record->Server, SMBC_CRED_MAX_SERVER);
    size_t User = BoundedLength(Record->User, SMBC_CRED_MAX_USER);
    size_t Domain = BoundedLength(Record->Domain, SMBC_CRED_MAX_DOMAIN);

    if (Server > SMBC_CRED_MAX_SERVER || User > SMBC_CRED_MAX_USER || Domain > SMBC_CRED_MAX_DOMAIN ||
        Record->PasswordLength > SMBC_CRED_MAX_PASSWORD)
        return 0;
    return SMBC_CRED_HEADER_SIZE + Server + User + Domain + Record->PasswordLength;
}

size_t
SmbcCredEncode(const SMBC_CRED_RECORD *Record, unsigned char *Buffer, size_t Size)
{
    size_t Server, User, Domain, Total, Offset = SMBC_CRED_HEADER_SIZE;

    Total = SmbcCredEncodedSize(Record);
    if (Total == 0 || Size < Total)
        return 0;
    Server = strlen(Record->Server);
    User = strlen(Record->User);
    Domain = strlen(Record->Domain);

    Buffer[0] = 'S';
    Buffer[1] = 'M';
    Buffer[2] = 'B';
    Buffer[3] = 'C';
    Put32(Buffer + 4, SMBC_CRED_VERSION);
    Put32(Buffer + 8, Record->Flags);
    Put32(Buffer + 12, Record->Failures);
    Put64(Buffer + 16, Record->LastFailureTime);
    Put16(Buffer + 24, (unsigned long)Server);
    Put16(Buffer + 26, (unsigned long)User);
    Put16(Buffer + 28, (unsigned long)Domain);
    Put16(Buffer + 30, Record->PasswordLength);

    memcpy(Buffer + Offset, Record->Server, Server);
    Offset += Server;
    memcpy(Buffer + Offset, Record->User, User);
    Offset += User;
    memcpy(Buffer + Offset, Record->Domain, Domain);
    Offset += Domain;
    if (Record->PasswordLength != 0)
        memcpy(Buffer + Offset, Record->Password, Record->PasswordLength);
    return Total;
}

int
SmbcCredDecode(const unsigned char *Buffer, size_t Size, SMBC_CRED_RECORD *Record)
{
    unsigned long Server, User, Domain, Password;

    memset(Record, 0, sizeof(*Record));
    if (Buffer == NULL || Size < SMBC_CRED_HEADER_SIZE)
        return 0;
    if (Buffer[0] != 'S' || Buffer[1] != 'M' || Buffer[2] != 'B' || Buffer[3] != 'C')
        return 0;
    if (Get32(Buffer + 4) != SMBC_CRED_VERSION)
        return 0;
    Server = Get16(Buffer + 24);
    User = Get16(Buffer + 26);
    Domain = Get16(Buffer + 28);
    Password = Get16(Buffer + 30);
    if (Server > SMBC_CRED_MAX_SERVER || User > SMBC_CRED_MAX_USER || Domain > SMBC_CRED_MAX_DOMAIN ||
        Password > SMBC_CRED_MAX_PASSWORD)
        return 0;
    if (SMBC_CRED_HEADER_SIZE + (size_t)Server + User + Domain + Password != Size)
        return 0;
    /* the names are strings: a terminator inside one would rename the record */
    if (memchr(Buffer + SMBC_CRED_HEADER_SIZE, 0, Server + User + Domain) != NULL)
        return 0;

    memcpy(Record->Server, Buffer + SMBC_CRED_HEADER_SIZE, Server);
    memcpy(Record->User, Buffer + SMBC_CRED_HEADER_SIZE + Server, User);
    memcpy(Record->Domain, Buffer + SMBC_CRED_HEADER_SIZE + Server + User, Domain);
    memcpy(Record->Password, Buffer + SMBC_CRED_HEADER_SIZE + Server + User + Domain, Password);
    Record->PasswordLength = Password;
    Record->Flags = Get32(Buffer + 8);
    Record->Failures = Get32(Buffer + 12);
    Record->LastFailureTime = Get64(Buffer + 16);
    return 1;
}

size_t
SmbcCredKeyName(const char *Server, char *Name, size_t Size)
{
    size_t Length = 0;

    if (Size == 0)
        return 0;
    Name[0] = 0;
    while (*Server == '\\' || *Server == '/')
        Server++;
    while (*Server != 0 && *Server != '\\' && *Server != '/')
    {
        char c = *Server++;

        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (Length + 1 >= Size)
            return 0;
        Name[Length++] = c;
    }
    Name[Length] = 0;
    return Length;
}

int
SmbcCredQuarantined(const SMBC_CRED_RECORD *Record, unsigned long long Now)
{
    if (Record->Failures == 0)
        return 0;
    /* a clock that went backwards keeps the quarantine until the count expires by itself */
    if (Now < Record->LastFailureTime)
        return 1;
    return (Now - Record->LastFailureTime) < SMBC_CRED_QUARANTINE_100NS;
}

/* ---- the prompt's answer (plain C) ------------------------------------------------------------ */

size_t
SmbcCredAnswerEncode(const SMBC_CRED_ANSWER *Answer, unsigned char *Buffer, size_t Size)
{
    size_t User = 0, Domain = 0, Password = 0, Total, Offset = SMBC_CRED_ANSWER_SIZE;

    if (Answer->Result == SMBC_CRED_ANSWER_ANSWERED)
    {
        User = BoundedLength(Answer->User, SMBC_CRED_MAX_USER);
        Domain = BoundedLength(Answer->Domain, SMBC_CRED_MAX_DOMAIN);
        Password = Answer->PasswordLength;
    }
    if (User > SMBC_CRED_MAX_USER || Domain > SMBC_CRED_MAX_DOMAIN || Password > SMBC_CRED_MAX_PASSWORD ||
        Answer->Result < SMBC_CRED_ANSWER_ANSWERED || Answer->Result > SMBC_CRED_ANSWER_GUEST)
        return 0;
    Total = SMBC_CRED_ANSWER_SIZE + User + Domain + Password;
    if (Size < Total)
        return 0;
    Put32(Buffer, SMBC_CRED_ANSWER_MAGIC);
    Put32(Buffer + 4, (unsigned long)Answer->Result);
    Put32(Buffer + 8, Answer->Remember ? 1u : 0u);
    Put32(Buffer + 12, (unsigned long)User);
    Put32(Buffer + 16, (unsigned long)Domain);
    Put32(Buffer + 20, (unsigned long)Password);
    if (User != 0)
        memcpy(Buffer + Offset, Answer->User, User);
    Offset += User;
    if (Domain != 0)
        memcpy(Buffer + Offset, Answer->Domain, Domain);
    Offset += Domain;
    if (Password != 0)
        memcpy(Buffer + Offset, Answer->Password, Password);
    return Total;
}

int
SmbcCredAnswerDecode(const unsigned char *Buffer, size_t Size, SMBC_CRED_ANSWER *Answer)
{
    unsigned long User, Domain, Password;

    memset(Answer, 0, sizeof(*Answer));
    if (Buffer == NULL || Size < SMBC_CRED_ANSWER_SIZE || Get32(Buffer) != SMBC_CRED_ANSWER_MAGIC)
        return 0;
    Answer->Result = (int)Get32(Buffer + 4);
    Answer->Remember = Get32(Buffer + 8) != 0;
    User = Get32(Buffer + 12);
    Domain = Get32(Buffer + 16);
    Password = Get32(Buffer + 20);
    if (Answer->Result < SMBC_CRED_ANSWER_ANSWERED || Answer->Result > SMBC_CRED_ANSWER_GUEST)
        return 0;
    if (Answer->Result != SMBC_CRED_ANSWER_ANSWERED)
        User = Domain = Password = 0;
    if (User > SMBC_CRED_MAX_USER || Domain > SMBC_CRED_MAX_DOMAIN || Password > SMBC_CRED_MAX_PASSWORD)
        return 0;
    if (SMBC_CRED_ANSWER_SIZE + (size_t)User + Domain + Password != Size)
        return 0;
    if (memchr(Buffer + SMBC_CRED_ANSWER_SIZE, 0, User + Domain) != NULL)
        return 0;
    memcpy(Answer->User, Buffer + SMBC_CRED_ANSWER_SIZE, User);
    memcpy(Answer->Domain, Buffer + SMBC_CRED_ANSWER_SIZE + User, Domain);
    memcpy(Answer->Password, Buffer + SMBC_CRED_ANSWER_SIZE + User + Domain, Password);
    Answer->PasswordLength = Password;
    return 1;
}

unsigned long
SmbcCredPromptWait(unsigned long BudgetMs, unsigned long ElapsedMs)
{
    unsigned long Left = ElapsedMs < BudgetMs ? BudgetMs - ElapsedMs : 0;

    if (Left > SMBC_CRED_LOGON_RESERVE_MS + SMBC_CRED_PROMPT_MIN_MS)
        return Left - SMBC_CRED_LOGON_RESERVE_MS;
    return Left / 2;
}

#if !defined(SMBC_CREDS_HOST_TEST) && !defined(SMBC_CREDS_CODECS_ONLY)
/* ---- the store, the prompt and the CONNECT (the service, as SYSTEM) ---------------------------- */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#ifdef SMBC_CREDS_STORE_ONLY
/* a program that only stores (net use): no engine, no log, no libsmb2 */
#define SmbcLog(...) do { } while (0)
#else
#include <wtsapi32.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include "smbc.h"
#include "policy.h"
#include "servers.h"
#endif

#define SMBC_CRED_KEY          L"SOFTWARE\\LiberNT\\SmbClient\\Credentials"
#define SMBC_CRED_PENDING_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Credentials\\.pending"
#define SMBC_CRED_PROMPT_KEY   L"SOFTWARE\\LiberNT\\SmbClient\\Prompt"
#define SMBC_CRED_ANSWER_FILE  L"AnswerFile"     /* the test mode: the harness points the helper at a file */
#define SMBC_CRED_HELPER       L"smbcred.exe"
#define SMBC_CRED_PIPE_PREFIX  L"\\\\.\\pipe\\smbc-cred-"
#define SMBC_CRED_LATE_WAIT_MS (10 * 60 * 1000)  /* how long a late answer is still accepted */
#define SMBC_CRED_RECORD_MAX   (SMBC_CRED_HEADER_SIZE + SMBC_CRED_MAX_SERVER + SMBC_CRED_MAX_USER + \
                                SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_PASSWORD)
#define SMBC_CRED_PATH_CHARS   (SMBC_CRED_MAX_SERVER + 96)
#define SMBC_CRED_SESSION_MAX   8              /* session-only accounts the engine keeps in memory */

#ifndef SMBC_CREDS_STORE_ONLY
/* the logon's reserve (creds.h) is the redirector's command budget */
typedef char SMBC_CRED_RESERVE_IS_COMMAND_BUDGET[(SMBC_CRED_LOGON_RESERVE_MS == SMB2_RDR_COMMAND_BUDGET_MS) ? 1 : -1];

/* the private data the engine hands the callback: engine.c's SMBC_CB, field for field */
typedef struct _SMBC_CRED_CB {
    int Done;
    int Status;
    void *Data;
} SMBC_CRED_CB, *PSMBC_CRED_CB;

/* what the late-answer thread keeps: the pipe, the server, and the prompt slot it completes */
typedef struct _SMBC_CRED_LATE {
    HANDLE Pipe;
    CHAR Key[SMBC_CRED_MAX_SERVER + 1];
    struct _SMBC_CRED_PROMPT *Slot;
} SMBC_CRED_LATE, *PSMBC_CRED_LATE;

/* one prompt per (server, logon) while it is outstanding: a connect that comes while the user is
 * being asked joins that prompt instead of asking again; a cancelled prompt is remembered briefly */
#define SMBC_CRED_PROMPT_SLOTS  8
#define SMBC_CRED_CANCEL_MS     5000   /* the shell's creates already waiting on that server fail at once instead of asking again; a later, deliberate access prompts */
#define SMBC_CRED_PROMPT_PENDING 0     /* the slot's own state while the helper is out */

typedef struct _SMBC_CRED_PROMPT {
    BOOL InUse;
    CHAR Key[SMBC_CRED_MAX_SERVER + 1];
    LUID LogonId;
    HANDLE Event;                 /* set when State leaves PENDING */
    int State;                    /* SMBC_CRED_PROMPT_PENDING, else a policy.h SMBC_PROMPT_* */
    ULONGLONG Done;               /* GetTickCount64() when State left PENDING */
    SMBC_CRED_ANSWER Answer;      /* the account with ANSWERED and GUEST */
} SMBC_CRED_PROMPT, *PSMBC_CRED_PROMPT;
#endif

static const char g_CredEntropy[] = "LiberNT SmbClient credential record, version 1";
static SMBC_CRED_RECORD g_Session[SMBC_CRED_SESSION_MAX];   /* `net use` without persistence */
static int g_SessionCount = 0;
#ifndef SMBC_CREDS_STORE_ONLY
static CHAR g_LastReason[64] = "";    /* what the ring prints after "connect <server>" */
static ULONG g_PromptSerial = 0;
static SMBC_CRED_PROMPT g_Prompts[SMBC_CRED_PROMPT_SLOTS];   /* the callers hold g_SessionsLock; the late thread completes a PENDING slot and touches nothing else */
static VOID SmbcPromptComplete(PSMBC_CRED_PROMPT Slot, int State, const SMBC_CRED_ANSWER *Answer);
#endif

/* ---- conversions ------------------------------------------------------------------------------- */

static BOOL
SmbcCredUtf8ToWide(const char *Text, PWSTR Wide, ULONG Chars)
{
    return MultiByteToWideChar(CP_UTF8, 0, Text, -1, Wide, (int)Chars) > 0;
}

static BOOL
SmbcCredWideToUtf8(PCWSTR Text, char *Utf8, ULONG Size)
{
    int Length = WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, (int)Size - 1, NULL, NULL);

    if (Length <= 0)
        return FALSE;
    Utf8[Length] = 0;
    return TRUE;
}

static BOOL
SmbcCredAcpToWide(const char *Text, PWSTR Wide, ULONG Chars)
{
    return MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, (int)Chars) > 0;
}

/* the server's key name from its UTF-16 name */
static BOOL
SmbcCredServerKey(PCWSTR Server, char *Key, size_t Size)
{
    CHAR Utf8[SMBC_CRED_MAX_SERVER + 1];

    if (!SmbcCredWideToUtf8(Server, Utf8, sizeof(Utf8)))
        return FALSE;
    return SmbcCredKeyName(Utf8, Key, Size) != 0;
}

/* the path Credentials\[.pending\]<server> */
static VOID
SmbcCredServerPath(BOOL Pending, const char *Key, PWSTR Path, ULONG Chars)
{
    WCHAR KeyName[SMBC_CRED_MAX_SERVER + 1];

    if (!SmbcCredUtf8ToWide(Key, KeyName, ARRAYSIZE(KeyName)))
        KeyName[0] = 0;
    _snwprintf(Path, Chars - 1, L"%s\\%s", Pending ? SMBC_CRED_PENDING_KEY : SMBC_CRED_KEY, KeyName);
    Path[Chars - 1] = 0;
}

static ULONGLONG
SmbcCredNow(VOID)
{
    ULARGE_INTEGER Now;

    GetSystemTimeAsFileTime((LPFILETIME)&Now);
    return Now.QuadPart;
}

/* ---- DPAPI -------------------------------------------------------------------------------------- */

static BOOL
SmbcCredProtect(const unsigned char *Plain, ULONG Length, unsigned char **Blob, PULONG BlobLength)
{
    DATA_BLOB In, Out, Entropy;
    BOOL Ok;

    In.pbData = (BYTE *)Plain;
    In.cbData = Length;
    Entropy.pbData = (BYTE *)g_CredEntropy;
    Entropy.cbData = sizeof(g_CredEntropy) - 1;
    Ok = CryptProtectData(&In, L"LiberNT SMB client credential", &Entropy, NULL, NULL,
                          CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN, &Out);
    if (!Ok)
        return FALSE;
    *Blob = malloc(Out.cbData);
    if (*Blob == NULL)
    {
        LocalFree(Out.pbData);
        return FALSE;
    }
    memcpy(*Blob, Out.pbData, Out.cbData);
    *BlobLength = Out.cbData;
    LocalFree(Out.pbData);
    return TRUE;
}

static BOOL
SmbcCredUnprotect(const unsigned char *Blob, ULONG Length, unsigned char **Plain, PULONG PlainLength)
{
    DATA_BLOB In, Out, Entropy;
    BOOL Ok;

    In.pbData = (BYTE *)Blob;
    In.cbData = Length;
    Entropy.pbData = (BYTE *)g_CredEntropy;
    Entropy.cbData = sizeof(g_CredEntropy) - 1;
    Ok = CryptUnprotectData(&In, NULL, &Entropy, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out);
    if (!Ok)
        return FALSE;
    *Plain = malloc(Out.cbData);
    if (*Plain == NULL)
    {
        LocalFree(Out.pbData);
        return FALSE;
    }
    memcpy(*Plain, Out.pbData, Out.cbData);
    *PlainLength = Out.cbData;
    LocalFree(Out.pbData);
    return TRUE;
}

/* ---- the registry ------------------------------------------------------------------------------ */

/* the Credentials keys: SYSTEM and Administrators, nobody else (the pending records are in the clear) */
static BOOL
SmbcCredCreateKey(PCWSTR Path, REGSAM Access, HKEY *Key)
{
    SECURITY_ATTRIBUTES Attributes;
    PSECURITY_DESCRIPTOR Descriptor = NULL;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.nLength = sizeof(Attributes);
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;KA;;;SY)(A;;KA;;;BA)",
                                                            SDDL_REVISION_1, &Descriptor, NULL))
    {
        Attributes.lpSecurityDescriptor = Descriptor;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, Access, &Attributes, Key, NULL) == ERROR_SUCCESS)
        {
            LocalFree(Descriptor);
            return TRUE;
        }
        SmbcLog("smbc: creds: cannot create %S with the SYSTEM/Administrators ACL (error %lu); plain\n",
                Path, GetLastError());
        LocalFree(Descriptor);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, Access, NULL, Key, NULL) != ERROR_SUCCESS)
    {
        SmbcLog("smbc: creds: cannot create %S, error %lu\n", Path, GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL
SmbcCredWriteValue(HKEY Key, const char *User, const unsigned char *Data, ULONG Length)
{
    WCHAR Name[SMBC_CRED_MAX_USER + 1];

    if (!SmbcCredUtf8ToWide(User, Name, ARRAYSIZE(Name)))
        return FALSE;
    return RegSetValueExW(Key, Name, 0, REG_BINARY, Data, Length) == ERROR_SUCCESS;
}

static BOOL
SmbcCredWriteRecord(BOOL Pending, const SMBC_CRED_RECORD *Record)
{
    unsigned char Plain[SMBC_CRED_RECORD_MAX];
    unsigned char *Blob = NULL;
    WCHAR Path[SMBC_CRED_PATH_CHARS];
    char Key[SMBC_CRED_MAX_SERVER + 1];
    HKEY ServerKey;
    ULONG BlobLength = 0;
    size_t Size;
    BOOL Ok;

    Size = SmbcCredEncode(Record, Plain, sizeof(Plain));
    if (Size == 0 || SmbcCredKeyName(Record->Server, Key, sizeof(Key)) == 0)
    {
        SmbcLog("smbc: creds: record does not fit\n");
        return FALSE;
    }
    if (!Pending)
    {
        if (!SmbcCredProtect(Plain, (ULONG)Size, &Blob, &BlobLength))
        {
            SmbcLog("smbc: creds: CryptProtectData failed with %lu\n", GetLastError());
            RtlZeroMemory(Plain, sizeof(Plain));
            return FALSE;
        }
    }
    SmbcCredServerPath(Pending, Key, Path, ARRAYSIZE(Path));
    Ok = SmbcCredCreateKey(Path, KEY_SET_VALUE, &ServerKey);
    if (Ok)
    {
        Ok = SmbcCredWriteValue(ServerKey, Record->User, Pending ? Plain : Blob, Pending ? (ULONG)Size : BlobLength);
        if (!Ok)
            SmbcLog("smbc: creds: cannot write %S\\%hs, error %lu\n", Path, Record->User, GetLastError());
        RegCloseKey(ServerKey);
    }
    free(Blob);
    RtlZeroMemory(Plain, sizeof(Plain));
    return Ok;
}

/* the service's half: the protected record under the server's key */
BOOL
SmbcCredsStore(const SMBC_CRED_RECORD *Record)
{
    return SmbcCredWriteRecord(FALSE, Record);
}

/* the command line's half: the record in the clear under .pending, until the service commits it */
static BOOL
SmbcCredsStorePending(const SMBC_CRED_RECORD *Record)
{
    return SmbcCredWriteRecord(TRUE, Record);
}

/* the store's entry point for other programs (`net use /user:`): the same pending record the
 * command line leaves; the service commits it into memory (Persistent == 0) or the protected store */
int
SmbcCredsPut(const char *Server, const char *User, const char *Domain, const char *Password, int Persistent)
{
    SMBC_CRED_RECORD Record;
    size_t Length;

    RtlZeroMemory(&Record, sizeof(Record));
    if (Server == NULL || User == NULL || SmbcCredKeyName(Server, Record.Server, sizeof(Record.Server)) == 0 ||
        BoundedLength(User, SMBC_CRED_MAX_USER) > SMBC_CRED_MAX_USER ||
        (Domain != NULL && BoundedLength(Domain, SMBC_CRED_MAX_DOMAIN) > SMBC_CRED_MAX_DOMAIN) ||
        User[0] == 0)
        return EINVAL;
    strcpy(Record.User, User);
    if (Domain != NULL)
        strcpy(Record.Domain, Domain);
    Length = Password != NULL ? strlen(Password) : 0;
    if (Length > SMBC_CRED_MAX_PASSWORD)
    {
        RtlZeroMemory(&Record, sizeof(Record));
        return EINVAL;
    }
    if (Length != 0)
        memcpy(Record.Password, Password, Length);
    Record.PasswordLength = (unsigned long)Length;
    Record.Flags = Persistent ? SMBC_CRED_FLAG_REMEMBER : SMBC_CRED_FLAG_SESSION;
    if (!SmbcCredsStorePending(&Record))
    {
        RtlZeroMemory(&Record, sizeof(Record));
        return GetLastError() == ERROR_ACCESS_DENIED ? EACCES : EIO;
    }
    RtlZeroMemory(&Record, sizeof(Record));
    return 0;
}

/* a session-only account (net use without persistence): the engine's memory, never the registry */
static VOID
SmbcCredSessionRemember(const SMBC_CRED_RECORD *Record)
{
    int i;

    for (i = 0; i < g_SessionCount; i++)
        if (strcmp(g_Session[i].Server, Record->Server) == 0 && strcmp(g_Session[i].User, Record->User) == 0)
            break;
    if (i == SMBC_CRED_SESSION_MAX)
        return;
    g_Session[i] = *Record;
    if (i == g_SessionCount)
        g_SessionCount++;
    SmbcLog("smbc: creds: session account for %s\\%s kept until the service stops\n", Record->Server, Record->User);
}

/* every pending record: protect it, write the real value, drop the pending one */
VOID
SmbcCredsCommitPending(VOID)
{
    WCHAR ServerName[SMBC_CRED_MAX_SERVER + 1], Path[SMBC_CRED_PATH_CHARS], RealPath[SMBC_CRED_PATH_CHARS];
    WCHAR UserName[SMBC_CRED_MAX_USER + 1];
    unsigned char Plain[SMBC_CRED_RECORD_MAX];
    HKEY Pending, PendingServer, RealKey;
    SMBC_CRED_RECORD Record;
    DWORD Index, ServerIndex = 0, NameChars, Size, Type, Committed = 0;
    char Key[SMBC_CRED_MAX_SERVER + 1];

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_CRED_PENDING_KEY, 0, KEY_ENUMERATE_SUB_KEYS, &Pending) != ERROR_SUCCESS)
        return;
    while (RegEnumKeyW(Pending, ServerIndex++, ServerName, ARRAYSIZE(ServerName)) == ERROR_SUCCESS)
    {
        if (!SmbcCredWideToUtf8(ServerName, Key, sizeof(Key)))
            continue;
        _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\%s", SMBC_CRED_PENDING_KEY, ServerName);
        Path[ARRAYSIZE(Path) - 1] = 0;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                          &PendingServer) != ERROR_SUCCESS)
            continue;
        SmbcCredServerPath(FALSE, Key, RealPath, ARRAYSIZE(RealPath));
        if (SmbcCredCreateKey(RealPath, KEY_SET_VALUE, &RealKey))
        {
            for (Index = 0;; Index++)
            {
                NameChars = ARRAYSIZE(UserName);
                Size = sizeof(Plain);
                if (RegEnumValueW(PendingServer, Index, UserName, &NameChars, NULL, &Type, Plain, &Size) !=
                    ERROR_SUCCESS)
                    break;
                /* a value that is not a record is not ours: it stays */
                if (Type != REG_BINARY || !SmbcCredDecode(Plain, Size, &Record))
                    continue;
                Record.Failures = 0;
                Record.LastFailureTime = 0;
                if (Record.Flags & SMBC_CRED_FLAG_SESSION)
                {
                    /* `net use` without persistence: the engine keeps it until it stops */
                    SmbcCredSessionRemember(&Record);
                    RegDeleteValueW(PendingServer, UserName);
                    Committed++;
                    continue;
                }
                Record.Flags |= SMBC_CRED_FLAG_REMEMBER;
                if (SmbcCredsStore(&Record))
                {
                    RegDeleteValueW(PendingServer, UserName);
                    Committed++;
                }
            }
            RegCloseKey(RealKey);
        }
        RegCloseKey(PendingServer);
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path); /* refuses while a value stays: retried next time */
    }
    RegCloseKey(Pending);
    RtlZeroMemory(Plain, sizeof(Plain));
    if (Committed != 0)
        SmbcLog("smbc: creds: committed %lu pending record(s)\n", Committed);
}

/* the first record of the server that is not quarantined: 1 found, 0 none */
int
SmbcCredsFind(const char *Key, SMBC_CRED_RECORD *Record, PULONG Quarantined)
{
    WCHAR Path[SMBC_CRED_PATH_CHARS], UserName[SMBC_CRED_MAX_USER + 1];
    unsigned char Blob[8192], *Plain;
    SMBC_CRED_RECORD Candidate;
    ULONGLONG Now;
    HKEY ServerKey;
    DWORD Index, NameChars, Size, Type, PlainLength, Bad = 0;
    int Found = 0;
    LONG Rc;

    *Quarantined = 0;
    Now = SmbcCredNow();
    for (Index = 0; Index < (DWORD)g_SessionCount; Index++)
    {
        if (strcmp(g_Session[Index].Server, Key) != 0)
            continue;
        if (SmbcCredQuarantined(&g_Session[Index], Now))
        {
            (*Quarantined)++;
            continue;
        }
        *Record = g_Session[Index];
        return 1;
    }
    SmbcCredServerPath(FALSE, Key, Path, ARRAYSIZE(Path));
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &ServerKey) != ERROR_SUCCESS)
        return 0;
    for (Index = 0;; Index++)
    {
        NameChars = ARRAYSIZE(UserName);
        Size = sizeof(Blob);
        Rc = RegEnumValueW(ServerKey, Index, UserName, &NameChars, NULL, &Type, Blob, &Size);
        if (Rc == ERROR_NO_MORE_ITEMS)
            break;
        if (Rc != ERROR_SUCCESS)
        {
            Bad++;
            continue;
        }
        if (Type != REG_BINARY || !SmbcCredUnprotect(Blob, Size, &Plain, &PlainLength))
        {
            Bad++;
            SmbcLog("smbc: creds: %S\\%S cannot be opened (error %lu)\n", Path, UserName, GetLastError());
            continue;
        }
        if (!SmbcCredDecode(Plain, PlainLength, &Candidate))
        {
            Bad++;
            SmbcLog("smbc: creds: %S\\%S is not a record\n", Path, UserName);
            free(Plain);
            continue;
        }
        free(Plain);
        if (SmbcCredQuarantined(&Candidate, Now))
        {
            (*Quarantined)++;
            SmbcLog("smbc: creds: %S\\%S is quarantined (%lu refused logon(s))\n", Path, UserName, Candidate.Failures);
            continue;
        }
        *Record = Candidate;
        Found = 1;
        break;
    }
    RegCloseKey(ServerKey);
    if (Found == 0 && Bad != 0)
        SmbcLog("smbc: creds: %s: %lu unreadable record(s)\n", Key, Bad);
    return Found;
}

VOID
SmbcCredsLogonFailed(SMBC_CRED_RECORD *Record)
{
    Record->Failures++;
    Record->LastFailureTime = SmbcCredNow();
    if (Record->Flags & SMBC_CRED_FLAG_SESSION)
        SmbcCredSessionRemember(Record);
    else
        SmbcCredsStore(Record);
    SmbcLog("smbc: creds: %s\\%s refused (%lu time(s)): quarantined for %lu minutes\n", Record->Server, Record->User,
            Record->Failures, (ULONG)(SMBC_CRED_QUARANTINE_100NS / 10000000ULL / 60));
}

VOID
SmbcCredsLogonSucceeded(SMBC_CRED_RECORD *Record)
{
    if (Record->Failures == 0)
        return;
    Record->Failures = 0;
    Record->LastFailureTime = 0;
    if (Record->Flags & SMBC_CRED_FLAG_SESSION)
        SmbcCredSessionRemember(Record);
    else
        SmbcCredsStore(Record);
}

/* one record, or every record of the server (User == NULL); TRUE when something was removed */
BOOL
SmbcCredsDelete(PCWSTR Server, PCWSTR User)
{
    WCHAR Path[SMBC_CRED_PATH_CHARS];
    char Key[SMBC_CRED_MAX_SERVER + 1];
    HKEY ServerKey;
    BOOL Ok = FALSE;

    if (!SmbcCredServerKey(Server, Key, sizeof(Key)))
        return FALSE;
    if (User == NULL)
    {
        SmbcCredServerPath(FALSE, Key, Path, ARRAYSIZE(Path));
        Ok = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path) == ERROR_SUCCESS;
        SmbcCredServerPath(TRUE, Key, Path, ARRAYSIZE(Path));
        if (RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path) == ERROR_SUCCESS)
            Ok = TRUE;
        return Ok;
    }
    SmbcCredServerPath(FALSE, Key, Path, ARRAYSIZE(Path));
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_SET_VALUE, &ServerKey) == ERROR_SUCCESS)
    {
        Ok = RegDeleteValueW(ServerKey, User) == ERROR_SUCCESS;
        RegCloseKey(ServerKey);
    }
    SmbcCredServerPath(TRUE, Key, Path, ARRAYSIZE(Path));
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_SET_VALUE, &ServerKey) == ERROR_SUCCESS)
    {
        if (RegDeleteValueW(ServerKey, User) == ERROR_SUCCESS)
            Ok = TRUE;
        RegCloseKey(ServerKey);
    }
    return Ok;
}

/* the names only: one "<server> <user>" per line, the pending ones marked; the count */
int
SmbcCredsList(PSTR Text, size_t Size)
{
    WCHAR ServerName[SMBC_CRED_MAX_SERVER + 1], UserName[SMBC_CRED_MAX_USER + 1], Path[SMBC_CRED_PATH_CHARS];
    BYTE Data[16];
    HKEY Root, ServerKey;
    DWORD Index, ServerIndex, NameChars, Type, Size2;
    int Used = 0, Length, Count = 0, Part;

    if (Size == 0)
        return 0;
    Text[0] = 0;
    for (Part = 0; Part < 2; Part++)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Part == 0 ? SMBC_CRED_KEY : SMBC_CRED_PENDING_KEY, 0,
                          KEY_ENUMERATE_SUB_KEYS, &Root) != ERROR_SUCCESS)
            continue;
        for (ServerIndex = 0; RegEnumKeyW(Root, ServerIndex++, ServerName, ARRAYSIZE(ServerName)) == ERROR_SUCCESS;)
        {
            _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\%s", Part == 0 ? SMBC_CRED_KEY : SMBC_CRED_PENDING_KEY,
                       ServerName);
            Path[ARRAYSIZE(Path) - 1] = 0;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &ServerKey) != ERROR_SUCCESS)
                continue;
            for (Index = 0;; Index++)
            {
                NameChars = ARRAYSIZE(UserName);
                Size2 = sizeof(Data);
                if (RegEnumValueW(ServerKey, Index, UserName, &NameChars, NULL, &Type, Data, &Size2) != ERROR_SUCCESS &&
                    GetLastError() != ERROR_MORE_DATA)
                    break;
                Length = _snprintf(Text + Used, Size - Used - 1, "%S %S%s\r\n", ServerName, UserName,
                                   Part ? " (pending)" : "");
                if (Length < 0 || (size_t)Length >= Size - Used - 1)
                    break;
                Used += Length;
                Count++;
            }
            RegCloseKey(ServerKey);
        }
        RegCloseKey(Root);
    }
    return Count;
}

/* ---- the command line: --cred-add, --cred-del, --cred-list -------------------------------------- */

/* the password from stdin: one line, the end of line dropped; never echoed, never logged */
static BOOL
SmbcCredReadPassword(char *Password, ULONG Size)
{
    ULONG Length;

    if (fgets(Password, (int)Size, stdin) == NULL)
        return FALSE;
    Length = (ULONG)strlen(Password);
    while (Length > 0 && (Password[Length - 1] == '\r' || Password[Length - 1] == '\n'))
        Password[--Length] = 0;
    return TRUE;
}

int
SmbcCredCli(int argc, char **argv)
{
    SMBC_CRED_RECORD Record;
    WCHAR Server[SMBC_CRED_MAX_SERVER + 1], User[SMBC_CRED_MAX_USER + 1];
    CHAR Key[SMBC_CRED_MAX_SERVER + 1], Text[8192];
    char UserUtf8A[SMBC_CRED_MAX_USER + 1];
    int Count;

    if (argc < 2 || strncmp(argv[1], "--cred-", 7) != 0)
        return -1;

    if (strcmp(argv[1], "--cred-list") == 0)
    {
        Count = SmbcCredsList(Text, sizeof(Text));
        printf("%s", Text);
        printf("%d record(s)\n", Count);
        return 0;
    }
    if (strcmp(argv[1], "--cred-add") == 0 && argc == 4)
    {
        RtlZeroMemory(&Record, sizeof(Record));
        if (!SmbcCredAcpToWide(argv[2], Server, ARRAYSIZE(Server)) ||
            !SmbcCredServerKey(Server, Key, sizeof(Key)))
        {
            printf("smbc: bad server name\n");
            return 1;
        }
        if (strlen(argv[3]) > SMBC_CRED_MAX_USER ||
            !SmbcCredAcpToWide(argv[3], User, ARRAYSIZE(User)) ||
            !SmbcCredWideToUtf8(User, UserUtf8A, sizeof(UserUtf8A)))
        {
            printf("smbc: bad user name\n");
            return 1;
        }
        lstrcpynA(Record.Server, Key, sizeof(Record.Server));
        lstrcpynA(Record.User, UserUtf8A, sizeof(Record.User));
        if (!SmbcCredReadPassword((char *)Record.Password, sizeof(Record.Password)))
        {
            printf("smbc: no password on stdin\n");
            return 1;
        }
        Record.PasswordLength = (ULONG)strlen((const char *)Record.Password);
        Record.Flags = SMBC_CRED_FLAG_REMEMBER;
        if (!SmbcCredsStorePending(&Record))
        {
            printf("smbc: cannot store the credential (run as an administrator)\n");
            RtlZeroMemory(&Record, sizeof(Record));
            return 1;
        }
        printf("smbc: credential for %s\\%s stored; the service commits it at its next start or connect\n",
               Record.Server, Record.User);
        RtlZeroMemory(&Record, sizeof(Record));
        return 0;
    }
    if (strcmp(argv[1], "--cred-del") == 0 && (argc == 3 || argc == 4))
    {
        if (!SmbcCredAcpToWide(argv[2], Server, ARRAYSIZE(Server)))
            return 1;
        if (argc == 4 && !SmbcCredAcpToWide(argv[3], User, ARRAYSIZE(User)))
            return 1;
        if (!SmbcCredsDelete(Server, argc == 4 ? User : NULL))
        {
            printf("smbc: no such credential\n");
            return 1;
        }
        return 0;
    }
    printf("smbc: usage: --cred-add \\\\server user < password | --cred-del \\\\server [user] | --cred-list\n");
    return 1;
}

/* ---- the prompt --------------------------------------------------------------------------------- */

#ifndef SMBC_CREDS_STORE_ONLY
/* the privileges the launch needs, enabled for this process */
static VOID
SmbcCredEnablePrivilege(LPCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges;
    LUID Luid;
    HANDLE Token;

    if (!LookupPrivilegeValueW(NULL, Name, &Luid))
        return;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Luid = Luid;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
    CloseHandle(Token);
}

/* the answer file of the test mode when the harness set one (REG_SZ under the Prompt key) */
static BOOL
SmbcCredAnswerFile(PWSTR File, ULONG Chars)
{
    HKEY Key;
    WCHAR Value[MAX_PATH];
    DWORD Type, Size = sizeof(Value);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_CRED_PROMPT_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(Key, SMBC_CRED_ANSWER_FILE, NULL, &Type, (LPBYTE)Value, &Size) != ERROR_SUCCESS ||
        Type != REG_SZ || Size < sizeof(WCHAR))
    {
        RegCloseKey(Key);
        return FALSE;
    }
    RegCloseKey(Key);
    Value[ARRAYSIZE(Value) - 1] = 0;
    if (Value[0] == 0)
        return FALSE;
    wcsncpy(File, Value, Chars - 1);
    File[Chars - 1] = 0;
    return TRUE;
}

/* exactly Bytes from the pipe before Deadline (ticks; 0 = no limit) */
static DWORD
SmbcCredPipeReadExact(HANDLE Pipe, PUCHAR Buffer, ULONG Bytes, ULONGLONG Deadline)
{
    OVERLAPPED Overlapped;
    HANDLE Event;
    DWORD Wait, Got = 0, Part, Error;

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Event == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    while (Got < Bytes)
    {
        RtlZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.hEvent = Event;
        Part = 0;
        if (!ReadFile(Pipe, Buffer + Got, Bytes - Got, &Part, &Overlapped))
        {
            Error = GetLastError();
            if (Error != ERROR_IO_PENDING && Error != ERROR_MORE_DATA)
            {
                /* the helper closed its end: the bytes so far are all there is */
                CloseHandle(Event);
                return Got != 0 ? ERROR_INVALID_DATA : Error;
            }
            if (Deadline != 0)
            {
                if (GetTickCount64() >= Deadline)
                {
                    CancelIo(Pipe);
                    CloseHandle(Event);
                    return ERROR_TIMEOUT;
                }
                Wait = (DWORD)(Deadline - GetTickCount64());
            }
            else
                Wait = INFINITE;
            if (WaitForSingleObject(Event, Wait) != WAIT_OBJECT_0)
            {
                CancelIo(Pipe);
                CloseHandle(Event);
                return ERROR_TIMEOUT;
            }
            if (!GetOverlappedResult(Pipe, &Overlapped, &Part, FALSE))
            {
                Error = GetLastError();
                CloseHandle(Event);
                return Got != 0 || Part != 0 ? ERROR_INVALID_DATA : Error;
            }
        }
        Got += Part;
    }
    CloseHandle(Event);
    return ERROR_SUCCESS;
}

/* the helper's connection and its answer; Launched is the tick the helper was started at (0: unknown) */
static DWORD
SmbcCredPipeRead(HANDLE Pipe, PSMBC_CRED_ANSWER Answer, ULONGLONG Deadline, DWORD Launched)
{
    UCHAR Header[SMBC_CRED_ANSWER_SIZE], *Message;
    SMBC_CRED_ANSWER Decoded;
    OVERLAPPED Overlapped;
    HANDLE Event;
    DWORD Wait, Moved, Error, Total;
    ULONG Lengths[3];

    RtlZeroMemory(&Overlapped, sizeof(Overlapped));
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Event == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Overlapped.hEvent = Event;
    if (ConnectNamedPipe(Pipe, &Overlapped))
        Error = ERROR_SUCCESS;
    else
    {
        Error = GetLastError();
        if (Error == ERROR_IO_PENDING)
        {
            if (Deadline != 0 && GetTickCount64() >= Deadline)
                Error = ERROR_TIMEOUT;
            else
            {
                Wait = Deadline != 0 ? (DWORD)(Deadline - GetTickCount64()) : INFINITE;
                Error = WaitForSingleObject(Event, Wait) == WAIT_OBJECT_0 ? ERROR_SUCCESS : ERROR_TIMEOUT;
            }
            if (Error != ERROR_SUCCESS)
                CancelIo(Pipe);
            else if (!GetOverlappedResult(Pipe, &Overlapped, &Moved, FALSE))
                Error = GetLastError();
        }
        else if (Error == ERROR_PIPE_CONNECTED)
            Error = ERROR_SUCCESS;
    }
    CloseHandle(Event);
    if (Error != ERROR_SUCCESS)
        return Error;
    /* the helper opened its end: its startup (the console, its images, its arguments) is over and the
     * dialog is next; the split of the chain's longest stage (DELAY.md) */
    if (Launched != 0)
        SmbcLog("smbc: creds: the helper is up after %lu ms (it opened the pipe)\n", GetTickCount() - Launched);

    Error = SmbcCredPipeReadExact(Pipe, Header, sizeof(Header), Deadline);
    if (Error != ERROR_SUCCESS)
        return Error;
    Lengths[0] = Get32(Header + 12);
    Lengths[1] = Get32(Header + 16);
    Lengths[2] = Get32(Header + 20);
    Total = SMBC_CRED_ANSWER_SIZE + Lengths[0] + Lengths[1] + Lengths[2];
    if (Total > sizeof(Header) + SMBC_CRED_MAX_USER + SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_PASSWORD)
        return ERROR_INVALID_DATA;
    Message = malloc(Total);
    if (Message == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    memcpy(Message, Header, sizeof(Header));
    Error = SmbcCredPipeReadExact(Pipe, Message + sizeof(Header), Total - sizeof(Header), Deadline);
    if (Error == ERROR_SUCCESS && !SmbcCredAnswerDecode(Message, Total, &Decoded))
        Error = ERROR_INVALID_DATA;
    if (Error == ERROR_SUCCESS)
        *Answer = Decoded;
    RtlZeroMemory(&Decoded, sizeof(Decoded));
    free(Message);
    return Error;
}

/* a late answer with "remember me" is stored: the next access works without typing again */
static DWORD WINAPI
SmbcCredLateAnswer(PVOID Context)
{
    PSMBC_CRED_LATE Late = Context;
    SMBC_CRED_ANSWER Answer;
    SMBC_CRED_RECORD Record;
    DWORD Error;

    RtlZeroMemory(&Answer, sizeof(Answer));
    Error = SmbcCredPipeRead(Late->Pipe, &Answer, GetTickCount64() + SMBC_CRED_LATE_WAIT_MS, 0);
    CloseHandle(Late->Pipe);
    if (Error == ERROR_SUCCESS && Answer.Result == SMBC_CRED_ANSWER_ANSWERED && Answer.Remember)
    {
        RtlZeroMemory(&Record, sizeof(Record));
        lstrcpynA(Record.Server, Late->Key, sizeof(Record.Server));
        lstrcpynA(Record.User, Answer.User, sizeof(Record.User));
        lstrcpynA(Record.Domain, Answer.Domain, sizeof(Record.Domain));
        memcpy(Record.Password, Answer.Password, Answer.PasswordLength);
        Record.PasswordLength = Answer.PasswordLength;
        Record.Flags = SMBC_CRED_FLAG_REMEMBER;
        if (SmbcCredsStore(&Record))
            SmbcLog("smbc: creds: late answer for %s\\%s stored (remember me)\n", Record.Server, Record.User);
        RtlZeroMemory(&Record, sizeof(Record));
    }
    /* the connect that opened this prompt is gone; one that joined it (or joins it) takes the answer */
    if (Error == ERROR_SUCCESS)
        SmbcPromptComplete(Late->Slot, Answer.Result == SMBC_CRED_ANSWER_ANSWERED ? SMBC_PROMPT_ANSWERED :
                           Answer.Result == SMBC_CRED_ANSWER_GUEST ? SMBC_PROMPT_GUEST : SMBC_PROMPT_CANCELLED, &Answer);
    else
        SmbcPromptComplete(Late->Slot, SMBC_PROMPT_NONE, NULL);
    RtlZeroMemory(&Answer, sizeof(Answer));
    free(Late);
    return 0;
}

/* the session the caller's logon is in: the console session (the LUID to session mapping of
 * LsaGetLogonSessionData has no server on this tree) */
static DWORD
SmbcCredSessionOfLogon(const LUID *LogonId)
{
    UNREFERENCED_PARAMETER(LogonId);
    return WTSGetActiveConsoleSessionId();
}

/* the prompt's slot of a (server, logon): the one that is outstanding or was answered last */
static PSMBC_CRED_PROMPT
SmbcPromptFind(const LUID *LogonId, const char *Key)
{
    int i;

    for (i = 0; i < SMBC_CRED_PROMPT_SLOTS; i++)
        if (g_Prompts[i].InUse && g_Prompts[i].LogonId.LowPart == LogonId->LowPart &&
            g_Prompts[i].LogonId.HighPart == LogonId->HighPart && strcmp(g_Prompts[i].Key, Key) == 0)
            return &g_Prompts[i];
    return NULL;
}

/* a slot for a new prompt of (server, logon): the one that prompt used last, else a free one, else
 * the oldest that is not pending (a pending one belongs to the late-answer thread) */
static PSMBC_CRED_PROMPT
SmbcPromptAcquire(const LUID *LogonId, const char *Key)
{
    PSMBC_CRED_PROMPT Slot = NULL, Free = NULL, Oldest = NULL;
    int i;

    for (i = 0; i < SMBC_CRED_PROMPT_SLOTS; i++)
    {
        if (g_Prompts[i].InUse && g_Prompts[i].LogonId.LowPart == LogonId->LowPart &&
            g_Prompts[i].LogonId.HighPart == LogonId->HighPart && strcmp(g_Prompts[i].Key, Key) == 0)
            Slot = &g_Prompts[i];
        else if (!g_Prompts[i].InUse)
        {
            if (Free == NULL)
                Free = &g_Prompts[i];
        }
        else if (g_Prompts[i].State != SMBC_CRED_PROMPT_PENDING &&
                 (Oldest == NULL || g_Prompts[i].Done < Oldest->Done))
            Oldest = &g_Prompts[i];
    }
    if (Slot != NULL && Slot->State == SMBC_CRED_PROMPT_PENDING)
        Slot = NULL;   /* never the one the late-answer thread still owns */
    if (Slot == NULL)
        Slot = Free;
    if (Slot == NULL)
        Slot = Oldest;
    if (Slot == NULL)
        return NULL;
    if (Slot->Event == NULL)
        Slot->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Slot->Event == NULL)
        return NULL;
    Slot->InUse = TRUE;
    Slot->LogonId = *LogonId;
    lstrcpynA(Slot->Key, Key, sizeof(Slot->Key));
    RtlZeroMemory(&Slot->Answer, sizeof(Slot->Answer));
    Slot->Done = 0;
    Slot->State = SMBC_CRED_PROMPT_PENDING;
    ResetEvent(Slot->Event);
    return Slot;
}

/* a prompt is over: the state (and the account) for a connect waiting on the slot. Without the lock:
 * a PENDING slot is never reused, so the pointer the late thread kept is still the slot. */
static VOID
SmbcPromptComplete(PSMBC_CRED_PROMPT Slot, int State, const SMBC_CRED_ANSWER *Answer)
{
    if (Slot == NULL)
        return;
    if (Answer != NULL && (State == SMBC_PROMPT_ANSWERED || State == SMBC_PROMPT_GUEST))
        Slot->Answer = *Answer;
    else
        RtlZeroMemory(&Slot->Answer, sizeof(Slot->Answer));
    Slot->Done = GetTickCount64();
    Slot->State = State;
    MemoryBarrier();
    SetEvent(Slot->Event);
}

/* start the helper in the caller's session and read its answer within DeadlineMs; the
 * prompt's result, with *Answer filled when a record came back (the caller frees it).
 * OwnSession: the caller is a console, the helper starts in its own session (no token switch).
 * Slot: the prompt's slot; a timeout leaves it PENDING for the late-answer thread */
static int
SmbcCredPromptRun(const LUID *LogonId, const char *Key, PCWSTR Server, PSMBC_CRED_ANSWER *Answer, DWORD DeadlineMs,
                  int OwnSession, PSMBC_CRED_PROMPT Slot)
{
    WCHAR PipeName[96], CommandLine[1024], AnswerFile[MAX_PATH], SystemDirectory[MAX_PATH];
    TOKEN_STATISTICS Statistics;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Attributes;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PSMBC_CRED_LATE Late;
    HANDLE Token = NULL, Pipe = INVALID_HANDLE_VALUE;
    DWORD SessionId, Error, Started;
    int Result;
    ULONG Serial;

    *Answer = NULL;
    SessionId = SmbcCredSessionOfLogon(LogonId);
    if (SessionId == 0xFFFFFFFF || SessionId == 0)
        return SMBC_PROMPT_NONE;
    SmbcCredEnablePrivilege(L"SeTcbPrivilege");
    SmbcCredEnablePrivilege(L"SeAssignPrimaryTokenPrivilege");
    SmbcCredEnablePrivilege(L"SeIncreaseQuotaPrivilege");
    if (OwnSession)
        SessionId = 0;   /* a console asking its own session: the helper just starts here */
    else if (!WTSQueryUserToken(SessionId, &Token))
    {
        SmbcLog("smbc: creds: no token for session %lu (error %lu): nobody to ask\n", SessionId, GetLastError());
        return SMBC_PROMPT_NONE;
    }
    Error = 0;
    if (GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Error))
        SmbcLog("smbc: creds: asking session %lu (its logon %08lX.%08lX)\n", SessionId,
                Statistics.AuthenticationId.HighPart, Statistics.AuthenticationId.LowPart);

    Serial = (ULONG)InterlockedIncrement((LONG *)&g_PromptSerial);
    _snwprintf(PipeName, ARRAYSIZE(PipeName) - 1, L"%s%lu-%lu", SMBC_CRED_PIPE_PREFIX, GetCurrentProcessId(), Serial);
    PipeName[ARRAYSIZE(PipeName) - 1] = 0;
    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.nLength = sizeof(Attributes);
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;WD)", SDDL_REVISION_1, &Descriptor, NULL))
        Attributes.lpSecurityDescriptor = Descriptor;
    Pipe = CreateNamedPipeW(PipeName, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 1024, 1024, 0, &Attributes);
    if (Descriptor != NULL)
        LocalFree(Descriptor);
    if (Pipe == INVALID_HANDLE_VALUE)
    {
        SmbcLog("smbc: creds: cannot create %S, error %lu\n", PipeName, GetLastError());
        CloseHandle(Token);
        return SMBC_PROMPT_NONE;
    }
    if (GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory)) == 0)
        wcscpy(SystemDirectory, L"C:\\system32");
    if (!SmbcCredAnswerFile(AnswerFile, ARRAYSIZE(AnswerFile)))
        AnswerFile[0] = 0;
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine) - 1,
               L"\"%s\\%s\" --pipe %s --server %s%s%s%s", SystemDirectory, SMBC_CRED_HELPER, PipeName, Server,
               AnswerFile[0] ? L" --test \"" : L"", AnswerFile, AnswerFile[0] ? L"\"" : L"");
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    RtlZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.lpDesktop = L"winsta0\\default";
    RtlZeroMemory(&Process, sizeof(Process));
    Started = GetTickCount();
    if (Token != NULL && CreateProcessAsUserW(Token, NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, SystemDirectory, &Startup, &Process))
        Result = 1;
    else
    {
        Error = GetLastError();
        if (Token != NULL)
            SmbcLog("smbc: creds: CreateProcessAsUser into session %lu failed with %lu; the helper starts in this session\n",
                    SessionId, Error);
        Result = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, SystemDirectory, &Startup, &Process) ? 2 : 0;
    }
    if (Result == 0)
    {
        SmbcLog("smbc: creds: cannot start the prompt helper, error %lu\n", GetLastError());
        CloseHandle(Pipe);
        CloseHandle(Token);
        return SMBC_PROMPT_NONE;
    }
    SmbcLog("smbc: creds: prompt helper started in %s (session %lu, %lu ms, %s)\n",
            Result == 1 ? "the caller's session" : "the service's session", SessionId, GetTickCount() - Started,
            AnswerFile[0] ? "test mode" : "dialog");
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Token);

    *Answer = malloc(sizeof(**Answer));
    if (*Answer == NULL)
    {
        CloseHandle(Pipe);
        return SMBC_PROMPT_NONE;
    }
    RtlZeroMemory(*Answer, sizeof(**Answer));
    Error = SmbcCredPipeRead(Pipe, *Answer, GetTickCount64() + DeadlineMs, Started);
    if (Error == ERROR_SUCCESS)
    {
        CloseHandle(Pipe);
        SmbcLog("smbc: creds: the helper answered %s (%lu ms)\n",
                (*Answer)->Result == SMBC_CRED_ANSWER_ANSWERED ? "an account" :
                (*Answer)->Result == SMBC_CRED_ANSWER_GUEST ? "guest" : "cancelled", GetTickCount() - Started);
        if ((*Answer)->Result == SMBC_CRED_ANSWER_ANSWERED)
            return SMBC_PROMPT_ANSWERED;
        if ((*Answer)->Result == SMBC_CRED_ANSWER_GUEST)
            return SMBC_PROMPT_GUEST;
        free(*Answer);
        *Answer = NULL;
        return SMBC_PROMPT_CANCELLED;
    }
    if (Error == ERROR_TIMEOUT)
    {
        /* the user is still typing: a thread keeps the pipe and stores a remembered answer */
        Late = malloc(sizeof(*Late));
        if (Late != NULL)
        {
            Late->Pipe = Pipe;
            lstrcpynA(Late->Key, Key, sizeof(Late->Key));
            Late->Slot = Slot;
            if (CreateThread(NULL, 0, SmbcCredLateAnswer, Late, 0, NULL) != NULL)
            {
                SmbcLog("smbc: creds: no answer within %lu ms; a late answer is still taken and a later connect joins this prompt\n",
                        DeadlineMs);
                free(*Answer);
                *Answer = NULL;
                return SMBC_PROMPT_TIMEOUT;
            }
            free(Late);
        }
    }
    else
        SmbcLog("smbc: creds: the prompt helper did not answer (%lu)\n", Error);
    CloseHandle(Pipe);
    free(*Answer);
    *Answer = NULL;
    return SMBC_PROMPT_NONE;
}

/* the helper's prompt with its slot: every end but a timeout completes the slot here */
static int
SmbcCredPrompt(const LUID *LogonId, const char *Key, PCWSTR Server, PSMBC_CRED_ANSWER *Answer, DWORD DeadlineMs,
               int OwnSession, PSMBC_CRED_PROMPT Slot)
{
    int Result = SmbcCredPromptRun(LogonId, Key, Server, Answer, DeadlineMs, OwnSession, Slot);

    if (Result != SMBC_PROMPT_TIMEOUT)
        SmbcPromptComplete(Slot, Result, Result == SMBC_PROMPT_ANSWERED || Result == SMBC_PROMPT_GUEST ? *Answer : NULL);
    return Result;
}

/* the prompt of (server, logon), one at a time: the one already open is joined; a recent cancel
 * stands; otherwise the helper is asked and the slot follows what came of it */
static int
SmbcPromptShared(const LUID *LogonId, const char *Key, PCWSTR Server, PSMBC_CRED_ANSWER *Answer, DWORD PromptMs)
{
    PSMBC_CRED_PROMPT Slot;
    int Result;

    *Answer = NULL;
    Slot = SmbcPromptFind(LogonId, Key);
    if (Slot != NULL && Slot->State == SMBC_CRED_PROMPT_PENDING)
    {
        /* the user is being asked already: this connect waits for that answer within its own budget */
        SmbcLog("smbc: creds: %S: a prompt is already open for this logon: joining it for up to %lu ms\n", Server, PromptMs);
        if (WaitForSingleObject(Slot->Event, PromptMs) != WAIT_OBJECT_0 || Slot->State == SMBC_CRED_PROMPT_PENDING)
        {
            SmbcLog("smbc: creds: %S: the open prompt has no answer yet\n", Server);
            return SMBC_PROMPT_TIMEOUT;
        }
        Result = Slot->State;
        if (Result == SMBC_PROMPT_ANSWERED || Result == SMBC_PROMPT_GUEST)
        {
            *Answer = malloc(sizeof(**Answer));
            if (*Answer != NULL)
                **Answer = Slot->Answer;
            else
                Result = SMBC_PROMPT_NONE;
        }
        SmbcLog("smbc: creds: %S: the open prompt %s\n", Server,
                Result == SMBC_PROMPT_ANSWERED ? "answered an account" : Result == SMBC_PROMPT_GUEST ? "chose guest" :
                Result == SMBC_PROMPT_CANCELLED ? "was cancelled" : "ended without an answer");
        return Result;
    }
    if (Slot != NULL && Slot->State == SMBC_PROMPT_CANCELLED && GetTickCount64() - Slot->Done < SMBC_CRED_CANCEL_MS)
    {
        SmbcLog("smbc: creds: %S: the user cancelled this prompt %lu ms ago: failing at once\n", Server,
                (ULONG)(GetTickCount64() - Slot->Done));
        return SMBC_PROMPT_CANCELLED;
    }
    Slot = SmbcPromptAcquire(LogonId, Key);
    Result = SmbcCredPrompt(LogonId, Key, Server, Answer, PromptMs, 0, Slot);
    return Result;
}

/* ---- the logon on a context and its wait (the engine's loop, over the context) ------------------- */

static int
SmbcCredWait(struct smb2_context *Ctx, PSMBC_CRED_CB Cb, DWORD TimeoutMs)
{
    ULONGLONG Deadline = GetTickCount64() + TimeoutMs;

    while (!Cb->Done)
    {
        const t_socket *Sockets;
        WSAPOLLFD PollFds[8];
        size_t Count = 0, i;
        int Fallback = -1, Wait, Ready;
        ULONGLONG Now = GetTickCount64();

        if (Now >= Deadline)
            return WSAETIMEDOUT;
        Sockets = smb2_get_fds(Ctx, &Count, &Fallback);
        if (Count == 0 || Count > ARRAYSIZE(PollFds))
        {
            SmbcLog("smbc: creds: wait: %u sockets to poll (%s)\n", (ULONG)Count, smb2_get_error(Ctx));
            return EIO;
        }
        for (i = 0; i < Count; i++)
        {
            PollFds[i].fd = Sockets[i];
            PollFds[i].events = (short)smb2_which_events(Ctx);
            PollFds[i].revents = 0;
        }
        Wait = (int)(Deadline - Now);
        if (Wait > 1000)
            Wait = 1000;
        if (Fallback >= 0 && Fallback < Wait)
            Wait = Fallback;
        Ready = WSAPoll(PollFds, (ULONG)Count, Wait);
        if (Ready == SOCKET_ERROR)
            return -WSAGetLastError();
        if (Ready == 0 && Wait == Fallback)
        {
            if (smb2_service_fd(Ctx, INVALID_SOCKET, 0) < 0 && !Cb->Done)
                return EIO;
        }
        else if (Ready == 0)
        {
            if (smb2_service_fd(Ctx, PollFds[0].fd, 0) < 0 && !Cb->Done)
                return EIO;
        }
        else
        {
            for (i = 0; i < Count; i++)
            {
                if (PollFds[i].revents == 0)
                    continue;
                if (smb2_service_fd(Ctx, PollFds[i].fd, PollFds[i].revents) < 0 && !Cb->Done)
                    return EIO;
                break; /* servicing one socket can replace the other pending ones */
            }
        }
    }
    return Cb->Status;
}

/* the account on the context (guest when UseCredentials is FALSE), the logon and its wait:
 * 0, or what the hook returns (an errno, or an NT status as a negative int) */
static int
SmbcCredLogOn(PSMBC_SESSION Session, PCSTR Utf8Server, const SMBC_CRED_RECORD *Record, BOOL UseCredentials,
              int Sign, SMBC_CRED_CALLBACK Callback, PVOID Private, DWORD WaitMs)
{
    struct smb2_context *Ctx = Session->Ctx;
    int Status;

    smb2_set_sign(Ctx, Sign);
    if (UseCredentials)
    {
        smb2_set_user(Ctx, Record->User);
        smb2_set_password(Ctx, (const char *)Record->Password);
        smb2_set_domain(Ctx, Record->Domain[0] ? Record->Domain : NULL);
    }
    else
    {
        /* guest: an empty name and no password make libsmb2's session setup anonymous */
        smb2_set_user(Ctx, "");
        smb2_set_password(Ctx, NULL);
        smb2_set_domain(Ctx, NULL);
    }
    Status = smb2_connect_share_async(Ctx, Utf8Server, "IPC$", NULL, Callback, Private);
    if (Status == 0)
        Status = SmbcCredWait(Ctx, Private, WaitMs);
    return Status;
}

/* ---- CONNECT: the store, the policy, the prompt, then the logon (the engine's hook) ------------- */

/* the address the server was reached at (round 2, E5): the peer of the context's socket, for
 * the known-servers cache; empty when it is not an IPv4 peer */
static VOID
SmbcCredPeerAddress(struct smb2_context *Ctx, WCHAR *Text, ULONG Chars)
{
    struct sockaddr_in Peer;
    int Length = sizeof(Peer);
    const UCHAR *A;

    Text[0] = 0;
    if (Ctx == NULL || smb2_get_fd(Ctx) == INVALID_SOCKET)
        return;
    if (getpeername(smb2_get_fd(Ctx), (struct sockaddr *)&Peer, &Length) != 0 || Peer.sin_family != AF_INET)
        return;
    A = (const UCHAR *)&Peer.sin_addr;
    _snwprintf(Text, Chars - 1, L"%u.%u.%u.%u", A[0], A[1], A[2], A[3]);
    Text[Chars - 1] = 0;
}

/* a name the known-servers cache has an address for is reached at that address, not through the
 * system resolver (lane E's decision D3): the cache is asked first, the resolver answers only
 * when the cache has nothing fresh */
static PCSTR
SmbcCredTarget(PCWSTR Server, PCSTR Utf8Server, PSTR Buffer, ULONG Size)
{
    WCHAR Address[SMBC_SERVER_NAME_MAX];

    if (!SmbcServersAddress(Server, Address, ARRAYSIZE(Address)) || _wcsicmp(Address, Server) == 0)
        return Utf8Server;
    if (!SmbcCredWideToUtf8(Address, Buffer, Size))
        return Utf8Server;
    return Buffer;
}

PCSTR
SmbcCredsLastReason(VOID)
{
    return g_LastReason;
}

VOID
SmbcCredsStart(VOID)
{
    SmbcCredsCommitPending();
}

/* the library's result of a refused logon: the NT status (ours or the library's) or the errno.
 * The VM showed the library handing back a small errno with the NT status in its context, so the
 * context is read too (the engine's mapping does the same) */
static BOOL
SmbcCredLogonRefused(struct smb2_context *Ctx, int Status)
{
    ULONG Nt = Ctx != NULL ? (ULONG)smb2_get_nterror(Ctx) : 0;

    return Status == (int)(LONG)SMBC_STATUS_LOGON_FAILURE || Status == (int)(LONG)SMBC_STATUS_ACCESS_DENIED ||
           Status == -EACCES || Status == -EPERM || Nt == SMBC_STATUS_LOGON_FAILURE ||
           Nt == SMBC_STATUS_ACCESS_DENIED;
}

static BOOL
SmbcCredUpcallServer(PSMB2_UPCALL_HEADER Upcall, WCHAR *Server, ULONG Chars)
{
    ULONG Length = Upcall->Server.Length, Count = Length / sizeof(WCHAR);

    if (Length % sizeof(WCHAR) != 0 || Count >= Chars)
        return FALSE;
    if (Count != 0)
        memcpy(Server, (PCHAR)Upcall + Upcall->Server.Offset, Length);
    Server[Count] = 0;
    return Count != 0;
}

/* A live session exists for (server, logon session) and a CONNECT comes: TRUE when the store now
 * holds an account for that logon session that is not the one the session logged on with (the
 * caller typed other credentials: Windows refuses a second set for the same logon session, 1219),
 * FALSE when nothing was offered or the same account was. Round 4, item 2 (b). */
int
SmbcCredsSessionConflict(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session)
{
    WCHAR Server[SMBC_MAX_NAME + 1];
    CHAR Key[SMBC_CRED_MAX_SERVER + 1];
    SMBC_CRED_RECORD Record;
    ULONG Quarantined;
    int Found;

    if (!SmbcCredUpcallServer(Upcall, Server, ARRAYSIZE(Server)) || !SmbcCredServerKey(Server, Key, sizeof(Key)))
        return 0;
    SmbcCredsCommitPending();   /* what `net use /user:` just left is what this CONNECT offers */
    RtlZeroMemory(&Record, sizeof(Record));
    Found = SmbcCredsFind(Key, &Record, &Quarantined);
    if (Found != 1)
        return 0;
    if (!Session->HaveCred)
        return 1;   /* credentials offered to a guest session */
    Found = strcmp(Record.User, Session->Cred.User) != 0 || strcmp(Record.Domain, Session->Cred.Domain) != 0 ||
            Record.PasswordLength != Session->Cred.PasswordLength ||
            memcmp(Record.Password, Session->Cred.Password, Record.PasswordLength) != 0;
    RtlZeroMemory(&Record, sizeof(Record));
    return Found;
}

int
SmbcCredsConnect(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session, PCSTR Utf8Server,
                 SMBC_CRED_CALLBACK Callback, PVOID Private, PSMBC_RESOLVE Resolve)
{
    WCHAR Server[SMBC_MAX_NAME + 1], Address[SMBC_SERVER_NAME_MAX];
    CHAR Key[SMBC_CRED_MAX_SERVER + 1], Source[32] = "", Utf8Address[SMBC_MAX_NAME * 3 + 1];
    SMBC_CRED_RECORD Record;
    SMBC_POLICY_INPUT Policy;
    SMBC_POLICY_DECISION Decision;
    PSMBC_CRED_ANSWER Answer = NULL;
    PCSTR Target;
    DWORD PromptMs, WaitMs, Started = GetTickCount();
    ULONGLONG Started64 = GetTickCount64();
    ULONG Quarantined = 0;
    int Found, Status, PromptResult, Refused;

    g_LastReason[0] = 0;
    RtlZeroMemory(&Record, sizeof(Record));
    if (!SmbcCredUpcallServer(Upcall, Server, ARRAYSIZE(Server)) || !SmbcCredServerKey(Server, Key, sizeof(Key)))
        return (int)(LONG)SMBC_STATUS_INVALID_PARAMETER;

    /* what the command line left pending since the last start is committed first, so `smbc --cred-add`
     * followed by an access needs no restart (the VM proof showed the lookup missing it) */
    SmbcCredsCommitPending();
    Found = SmbcCredsFind(Key, &Record, &Quarantined);
    SmbcPolicyLoad(Server, 1, &Policy);   /* signing required unless a switch of the server's or the policy says otherwise */
    Policy.HaveCredentials = Found == 1;
    Policy.PromptResult = SMBC_PROMPT_NONE;
    if (Found == 1)
        lstrcpynA(Source, "stored", sizeof(Source));

    /* the connect budget bounds the prompt; the logon keeps its reserve of it */
    WaitMs = Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS;
    PromptMs = SmbcCredPromptWait(WaitMs, (DWORD)(GetTickCount64() - Started64));
    /* the lookup's share of the connect chain and which way this connect goes (DELAY.md) */
    SmbcLog("smbc: creds: connect %S: %s after %lu ms (the prompt gets %lu ms)\n", Server,
            Found == 1 ? "a stored record, the logon comes first" :
            Quarantined != 0 ? "only a quarantined record, the prompt comes first" : "no record, the prompt comes first",
            GetTickCount() - Started, PromptMs);

    for (;;)
    {
        if (!Policy.HaveCredentials)
        {
            PromptResult = SmbcPromptShared(&Upcall->LogonId, Key, Server, &Answer, PromptMs);
            Policy.PromptResult = PromptResult;
            if (PromptResult == SMBC_PROMPT_ANSWERED)
            {
                lstrcpynA(Record.Server, Key, sizeof(Record.Server));
                lstrcpynA(Record.User, Answer->User, sizeof(Record.User));
                lstrcpynA(Record.Domain, Answer->Domain, sizeof(Record.Domain));
                memcpy(Record.Password, Answer->Password, Answer->PasswordLength);
                Record.PasswordLength = Answer->PasswordLength;
                Record.Flags = Answer->Remember ? SMBC_CRED_FLAG_REMEMBER : 0;
                lstrcpynA(Source, "the prompt", sizeof(Source));
                if (Answer->Remember && SmbcCredsStore(&Record))
                    lstrcpynA(Source, "the prompt, remembered", sizeof(Source));
                Policy.HaveCredentials = 1;
            }
            free(Answer);
            Answer = NULL;
        }

        if (SmbcPolicyDecide(&Policy, &Decision) != 0)
            return (int)(LONG)SMBC_STATUS_INVALID_PARAMETER;
        if (Decision.Deny != SMBC_POLICY_STATUS_SUCCESS)
        {
            lstrcpynA(g_LastReason, Policy.PromptResult == SMBC_PROMPT_CANCELLED ? "prompt cancelled" :
                      Decision.Deny == SMBC_POLICY_STATUS_CANCELLED ? "prompt cancelled" :
                      Decision.Deny == SMBC_POLICY_STATUS_NETWORK_ACCESS_DENIED ? "guest refused by policy" :
                      "credentials required: no record and no answer", sizeof(g_LastReason));
            SmbcLog("smbc: creds: CONNECT %S refused %08lX: %s (%lu quarantined record(s))\n", Server,
                    Decision.Deny, g_LastReason, Quarantined);
            return (int)(LONG)Decision.Deny;
        }
        SmbcLog("smbc: creds: CONNECT %S: %s%s%s, signing %s\n", Server, Source,
                Decision.UseCredentials ? " as " : "", Decision.UseCredentials ? Record.User : "",
                Decision.Sign ? "required" : "off");

        /* the LLMNR query engine.c started runs no longer than this: the cache it fills is read next */
        SmbcResolveServerEnd(Resolve, SMBC_RESOLVE_JOIN_MS, Server);
        Target = SmbcCredTarget(Server, Utf8Server, Utf8Address, sizeof(Utf8Address));
        if (Target != Utf8Server)
            SmbcLog("smbc: creds: CONNECT %S: reached at %hs (the known-servers cache) instead of the resolver\n",
                    Server, Target);
        Status = SmbcCredLogOn(Session, Target, &Record, Decision.UseCredentials, Decision.Sign, Callback,
                               Private, WaitMs);
        Refused = SmbcCredLogonRefused(Session->Ctx, Status);
        if (Status != 0)
        {
            /* only a record the store keeps is quarantined: an unremembered prompt is not */
            if (Refused && (Found == 1 || (Record.Flags & (SMBC_CRED_FLAG_REMEMBER | SMBC_CRED_FLAG_SESSION))))
                SmbcCredsLogonFailed(&Record);
            _snprintf(g_LastReason, sizeof(g_LastReason) - 1, "%s%s%s%s", Refused ? "logon refused" :
                      Status == -WSAETIMEDOUT ? "timed out" : "connect failed",
                      Decision.UseCredentials ? " as " : " (guest)", Decision.UseCredentials ? Record.User : "",
                      Refused ? " (wrong password?)" : "");
            /* the stored account was refused: the user is asked on this same connect with what is left of the budget */
            if (Refused && Found == 1)
            {
                Quarantined++;
                PromptMs = SmbcCredPromptWait(WaitMs, (DWORD)(GetTickCount64() - Started64));
                SmbcLog("smbc: creds: CONNECT %S: the stored record %s was refused: prompting on the same connect (the prompt gets %lu ms)\n",
                        Server, Record.User, PromptMs);
                RtlZeroMemory(&Record, sizeof(Record));
                if (PromptMs == 0)
                    return Status;
                Found = 0;
                Source[0] = 0;
                Policy.HaveCredentials = 0;
                Policy.PromptResult = SMBC_PROMPT_NONE;
                continue;
            }
            RtlZeroMemory(&Record, sizeof(Record));
            return Status;
        }
        break;
    }
    if (Found == 1 || (Record.Flags & (SMBC_CRED_FLAG_REMEMBER | SMBC_CRED_FLAG_SESSION)))
        SmbcCredsLogonSucceeded(&Record);
    /* the session keeps the account it logged on with: a reconnect (link.c) reuses it without asking */
    Session->Cred = Record;
    Session->HaveCred = Decision.UseCredentials;
    Session->Sign = Decision.Sign;
    Session->LinkState = SMBC_LINK_UP;
    Session->BackOffIndex = 0;
    Session->ReconnectAt = 0;
    SmbcLinkWatch(Session);
    /* the cache learned where the name was reached: the next connect by name goes there directly,
     * and the server is listed (`smbc --servers`, `net view`) after the first access */
    SmbcCredPeerAddress(Session->Ctx, Address, ARRAYSIZE(Address));
    if (!SmbcServersRemember(Server, Address[0] ? Address : NULL, L"connect", NULL))
        SmbcLog("smbc: creds: cannot write %S into the known-servers cache\n", Server);
    _snprintf(g_LastReason, sizeof(g_LastReason) - 1, "%s%s%s%s", Decision.UseCredentials ? "logged on from " : "guest",
              Decision.UseCredentials ? Source : "", Decision.UseCredentials ? " as " : "",
              Decision.UseCredentials ? Record.User : "");
    RtlZeroMemory(&Record, sizeof(Record));
    return 0;
}

/* link.c's reconnect: the session's own account on a fresh context, no lookup and no prompt */
int
SmbcCredsReconnect(PSMBC_SESSION Session, PCSTR Utf8Server, SMBC_CRED_CALLBACK Callback, PVOID Private, DWORD WaitMs)
{
    SMBC_CRED_RECORD Record;
    CHAR Utf8Address[SMBC_MAX_NAME * 3 + 1];
    PCSTR Target;
    int Status, Refused;

    Record = Session->Cred;
    Target = SmbcCredTarget(Session->Server, Utf8Server, Utf8Address, sizeof(Utf8Address));
    Status = SmbcCredLogOn(Session, Target, &Record, Session->HaveCred, Session->Sign, Callback, Private, WaitMs);
    Refused = SmbcCredLogonRefused(Session->Ctx, Status);
    if (Status == 0)
    {
        if (Record.Flags & (SMBC_CRED_FLAG_REMEMBER | SMBC_CRED_FLAG_SESSION))
        {
            SmbcCredsLogonSucceeded(&Record);
            Session->Cred = Record;
        }
        SmbcLog("smbc: creds: reconnected %S as %s%s\n", Session->Server, Session->HaveCred ? "" : "guest",
                Session->HaveCred ? Record.User : "");
    }
    else if (Refused && (Record.Flags & (SMBC_CRED_FLAG_REMEMBER | SMBC_CRED_FLAG_SESSION)))
    {
        SmbcCredsLogonFailed(&Record);
        Session->Cred = Record;
    }
    RtlZeroMemory(&Record, sizeof(Record));
    return Status;
}

/* the server's name widened (the store and the prompt speak UTF-16 to the caller's console) */
static PCWSTR
SmbcCredServerWide(const char *Server, PWSTR Wide, size_t Chars)
{
    if (MultiByteToWideChar(CP_UTF8, 0, Server, -1, Wide, (int)Chars) == 0)
        return NULL;
    return Wide;
}

/* The account the engine's CONNECT would use for Server (round 4b, item b: a console mode takes
 * it first): the stored record, found the way CONNECT finds it, the pending record of
 * `net use /user:` committed first. 1 with *Record filled (zero it when done), 0 when there is none. */
int
SmbcCredsLookup(const char *Server, SMBC_CRED_RECORD *Record)
{
    WCHAR Wide[SMBC_MAX_NAME + 1];
    CHAR Key[SMBC_CRED_MAX_SERVER + 1];
    ULONG Quarantined;

    RtlZeroMemory(Record, sizeof(*Record));
    if (SmbcCredServerWide(Server, Wide, ARRAYSIZE(Wide)) == NULL || !SmbcCredServerKey(Wide, Key, sizeof(Key)))
        return 0;
    SmbcCredsCommitPending();
    return SmbcCredsFind(Key, Record, &Quarantined) == 1;
}

/* The prompt for Server in the calling process' own session (a console, not the service), bounded
 * by PromptMs: the prompt's result (policy.h SMBC_PROMPT_*); with SMBC_PROMPT_ANSWERED *Record holds
 * the account (zero it when done). */
int
SmbcCredsPromptSelf(const char *Server, unsigned long PromptMs, SMBC_CRED_RECORD *Record)
{
    WCHAR Wide[SMBC_MAX_NAME + 1];
    CHAR Key[SMBC_CRED_MAX_SERVER + 1];
    LUID LogonId = {0, 0};
    PSMBC_CRED_ANSWER Answer;
    int Result;

    RtlZeroMemory(Record, sizeof(*Record));
    if (SmbcCredServerWide(Server, Wide, ARRAYSIZE(Wide)) == NULL || !SmbcCredServerKey(Wide, Key, sizeof(Key)))
        return SMBC_PROMPT_NONE;
    Result = SmbcCredPrompt(&LogonId, Key, Wide, &Answer, (DWORD)PromptMs, 1, NULL);
    if (Result == SMBC_PROMPT_ANSWERED)
    {
        lstrcpynA(Record->Server, Key, sizeof(Record->Server));
        lstrcpynA(Record->User, Answer->User, sizeof(Record->User));
        lstrcpynA(Record->Domain, Answer->Domain, sizeof(Record->Domain));
        memcpy(Record->Password, Answer->Password, Answer->PasswordLength);
        Record->PasswordLength = Answer->PasswordLength;
        Record->Flags = Answer->Remember ? SMBC_CRED_FLAG_REMEMBER : 0;
    }
    free(Answer);
    return Result;
}
#endif /* !SMBC_CREDS_STORE_ONLY */
#endif /* !SMBC_CREDS_HOST_TEST && !SMBC_CREDS_CODECS_ONLY */
