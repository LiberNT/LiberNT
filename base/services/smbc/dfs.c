/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Folders of a DFS namespace that are kept on other servers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The server of a namespace refuses a path that leads through one of its links; a referral (MS-DFSC) says which
 * share the link stands for. The open is answered like one that a symbolic link stopped, with the name on the other
 * server, and starts over there.
 */
#include "engine_core.h"
#include "cache.h"

#define SMBC_REFERRAL_REPLY   8192
#define SMBC_REFERRALS        16
#define SMBC_REFERRAL_LEVEL   4
#define SMBC_REFERRAL_DOMAIN  0x0002    /* MS-DFSC 2.2.5.3: the entry lists domains or their servers, not a share */

static USHORT
SmbcGet16(const UCHAR *Data)
{
    USHORT Value;

    memcpy(&Value, Data, sizeof(Value));
    return Value;
}

/* the share an entry of a referral stands for: "\server\share", in place and terminated; NULL without one */
static PCWSTR
SmbcReferralTarget(const UCHAR *Reply, ULONG Length, ULONG Index, PULONG Seconds)
{
    ULONG Offset = 8, Size, Name, End, i;
    USHORT Version;

    for (i = 0; ; i++)
    {
        if (Length - Offset < 8)
            return NULL;
        Version = SmbcGet16(Reply + Offset);
        Size = SmbcGet16(Reply + Offset + 2);
        if (Size < 8 || Size > Length - Offset)
            return NULL;
        if (i == Index)
            break;
        Offset += Size;
    }
    *Seconds = 300;
    if (Version == 1)
        Name = Offset + 8;
    else if (Version == 2 && Size >= 22)
    {
        memcpy(Seconds, Reply + Offset + 12, sizeof(*Seconds));
        Name = Offset + SmbcGet16(Reply + Offset + 20);
    }
    else if ((Version == 3 || Version == 4) && Size >= 18 && !(SmbcGet16(Reply + Offset + 6) & SMBC_REFERRAL_DOMAIN))
    {
        memcpy(Seconds, Reply + Offset + 8, sizeof(*Seconds));
        Name = Offset + SmbcGet16(Reply + Offset + 16);
    }
    else
        return NULL;
    if (Name % sizeof(WCHAR) != 0 || Name >= Length)
        return NULL;
    for (End = Name; ; End += sizeof(WCHAR))
    {
        if (Length - End < sizeof(WCHAR))
            return NULL;
        if (SmbcGet16(Reply + End) == 0)
            break;
    }
    if (End - Name < 4 * sizeof(WCHAR) || SmbcGet16(Reply + Name) != '\\' || SmbcGet16(Reply + Name + 2) == '\\')
        return NULL;
    return (PCWSTR)(Reply + Name);
}

/* how much of Path the referral covers, in characters; 0 when it is none */
static ULONG
SmbcReferralCovers(const UCHAR *Reply, ULONG Length, PCWSTR Path)
{
    ULONG Chars;

    if (Length < 8 || SmbcGet16(Reply + 2) == 0 || SmbcGet16(Reply) % sizeof(WCHAR) != 0)
        return 0;
    Chars = SmbcGet16(Reply) / sizeof(WCHAR);
    if (Chars > wcslen(Path))
        return 0;
    while (Chars != 0 && Path[Chars - 1] == '\\')
        Chars--;
    return Path[Chars] == 0 || Path[Chars] == '\\' ? Chars : 0;
}

static VOID
SmbcReferralFree(PSMBC_REFERRAL Referral)
{
    free(Referral->Reply);
    free(Referral->Prefix);
    free(Referral);
}

/* the caller holds Session->Lock */
VOID
SmbcReferralsForget(PSMBC_SESSION Session)
{
    PSMBC_REFERRAL Referral;

    while ((Referral = Session->Referrals) != NULL)
    {
        Session->Referrals = Referral->Next;
        SmbcReferralFree(Referral);
    }
}

/* a copy of the referral that the engine still has for Path; the longest one, as links may lie below links */
BOOL
SmbcReferralFind(PSMBC_SESSION Session, PCWSTR Path, PUCHAR *Reply, PULONG Length)
{
    PSMBC_REFERRAL *Link = &Session->Referrals, Referral, Best = NULL;
    ULONG Chars, Longest = 0;

    while ((Referral = *Link) != NULL)
    {
        if (GetTickCount64() >= Referral->Until)
        {
            *Link = Referral->Next;
            SmbcReferralFree(Referral);
            continue;
        }
        Chars = (ULONG)wcslen(Referral->Prefix);
        if (Chars > Longest && _wcsnicmp(Referral->Prefix, Path, Chars) == 0 && (Path[Chars] == 0 || Path[Chars] == '\\'))
        {
            Best = Referral;
            Longest = Chars;
        }
        Link = &Referral->Next;
    }
    if (Best == NULL || (*Reply = malloc(Best->Length)) == NULL)
        return FALSE;
    memcpy(*Reply, Best->Reply, Best->Length);
    *Length = Best->Length;
    return TRUE;
}

static VOID
SmbcReferralKeep(PSMBC_SESSION Session, PCWSTR Path, ULONG Chars, const UCHAR *Reply, ULONG Length, ULONG Seconds)
{
    PSMBC_REFERRAL Referral = calloc(1, sizeof(*Referral)), *Link;
    ULONG Count = 0;

    if (Referral == NULL)
        return;
    Referral->Prefix = calloc(Chars + 1, sizeof(WCHAR));
    Referral->Reply = malloc(Length);
    if (Referral->Prefix == NULL || Referral->Reply == NULL)
    {
        SmbcReferralFree(Referral);
        return;
    }
    memcpy(Referral->Prefix, Path, Chars * sizeof(WCHAR));
    memcpy(Referral->Reply, Reply, Length);
    Referral->Length = Length;
    Referral->Until = GetTickCount64() + (ULONGLONG)Seconds * 1000;
    Referral->Next = Session->Referrals;
    Session->Referrals = Referral;
    for (Link = &Session->Referrals; *Link != NULL; Link = &(*Link)->Next)
        if (++Count > SMBC_REFERRALS)
        {
            Referral = *Link;
            *Link = NULL;
            SmbcReferralFree(Referral);
            break;
        }
}

/* asks the server where Path is; the caller holds Session->Lock */
NTSTATUS
SmbcReferralAsk(PSMBC_SESSION Session, PCWSTR Path, DWORD TimeoutMs, PUCHAR *Reply, PULONG Length)
{
    struct smb2_ioctl_request Request;
    ULONG Bytes = (ULONG)(wcslen(Path) + 1) * sizeof(WCHAR), Seconds = 0, Covers = 0;
    PUCHAR Input, Output;
    SMBC_CONTROL_CB Cb;
    NTSTATUS Status;
    UINT32 TreeId;

    Status = SmbcConnectTree(Session, L"IPC$", TimeoutMs, &TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    Input = malloc(sizeof(USHORT) + Bytes);
    Output = malloc(SMBC_REFERRAL_REPLY);
    if (Input == NULL || Output == NULL)
    {
        free(Input);
        free(Output);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    *(PUSHORT)Input = SMBC_REFERRAL_LEVEL;
    memcpy(Input + sizeof(USHORT), Path, Bytes);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.ctl_code = SMB2_FSCTL_DFS_GET_REFERRALS;
    memset(Request.file_id, 0xFF, sizeof(Request.file_id));
    Request.input = Input;
    Request.input_count = sizeof(USHORT) + Bytes;
    Request.max_output_response = SMBC_REFERRAL_REPLY;
    Request.flags = SMB2_0_IOCTL_IS_FSCTL;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Buffer = Output;
    Cb.Capacity = SMBC_REFERRAL_REPLY;
    Status = SmbcConnectionCommand(Session, smb2_cmd_ioctl_raw_async(Session->Ctx, &Request, SmbcControlCallback, &Cb),
                                   &Cb.Core, TimeoutMs, TRUE);
    free(Input);
    if (Status == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW)
        Status = SMBC_STATUS_SUCCESS;
    if (Status == SMBC_STATUS_SUCCESS)
        Covers = SmbcReferralCovers(Output, Cb.Length, Path);
    if (Covers == 0 || SmbcReferralTarget(Output, Cb.Length, 0, &Seconds) == NULL)
    {
        free(Output);
        return Status != SMBC_STATUS_SUCCESS ? Status : SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    }
    SmbcReferralKeep(Session, Path, Covers, Output, Cb.Length, Seconds);
    *Reply = Output;
    *Length = Cb.Length;
    return SMBC_STATUS_SUCCESS;
}

static BOOL
SmbcReferralServer(PCWSTR Target, PWSTR Server)
{
    PCWSTR End = wcschr(Target + 1, '\\');
    SIZE_T Chars = End != NULL ? (SIZE_T)(End - Target) - 1 : wcslen(Target + 1);

    if (Chars > SMBC_MAX_NAME)
        return FALSE;
    memcpy(Server, Target + 1, Chars * sizeof(WCHAR));
    Server[Chars] = 0;
    return TRUE;
}

static BOOL
SmbcReferralAnswers(PCWSTR Server, const LUID *LogonId, DWORD TimeoutMs)
{
    PSMBC_SESSION Session;
    NTSTATUS Status;

    Session = SmbcSessionAcquire(Server, LogonId);
    if (Session == NULL)
        return FALSE;
    EnterCriticalSection(&Session->Lock);
    Status = SmbcLinkConnect(Session, NULL, TimeoutMs);
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    return Status == SMBC_STATUS_SUCCESS;
}

/* Path on the first of the servers that answers, as the data of a link that stops an open; no lock is held */
NTSTATUS
SmbcReferralLink(const UCHAR *Reply, ULONG ReplyLength, PCWSTR Path, const LUID *LogonId,
                 const SMBC_CRED_RECORD *Account, DWORD TimeoutMs, PUCHAR Buffer, ULONG Capacity, PULONG Length)
{
    static const WCHAR Prefix[] = L"\\??\\UNC";
    ULONG Covers = SmbcReferralCovers(Reply, ReplyLength, Path), Count, Seconds, Chars, i;
    WCHAR Server[SMBC_MAX_NAME + 1];
    PCWSTR Target = NULL, Other;
    PSMBC_LINK_DATA Link;
    PWCHAR Name;

    if (Covers == 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    Count = SmbcGet16(Reply + 2);
    for (i = 0; i < Count; i++)
    {
        Other = SmbcReferralTarget(Reply, ReplyLength, i, &Seconds);
        if (Other == NULL)
            continue;
        if (Target == NULL)
            Target = Other;
        if (!SmbcReferralServer(Other, Server))
            continue;
        if (Account != NULL)
            SmbcLogonLend(Server, LogonId, Account);
        if (Count == 1 || SmbcReferralAnswers(Server, LogonId, TimeoutMs / Count))
        {
            Target = Other;
            break;
        }
    }
    if (Target == NULL)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    Chars = (ULONG)(ARRAYSIZE(Prefix) - 1 + wcslen(Target) + wcslen(Path + Covers));
    if (Chars > UNICODE_STRING_MAX_CHARS / 2)
        return SMBC_STATUS_OBJECT_NAME_INVALID;
    *Length = FIELD_OFFSET(SMBC_LINK_DATA, Names) + Chars * sizeof(WCHAR);
    if (*Length > Capacity)
        return SMBC_STATUS_STOPPED_ON_SYMLINK;
    Link = (PSMBC_LINK_DATA)Buffer;
    RtlZeroMemory(Link, FIELD_OFFSET(SMBC_LINK_DATA, Names));
    Link->Tag = IO_REPARSE_TAG_SYMLINK;
    Link->DataLength = (USHORT)(*Length - FIELD_OFFSET(SMBC_LINK_DATA, NameOffset));
    Link->NameLength = Link->PrintNameLength = (USHORT)(Chars * sizeof(WCHAR));
    Name = (PWCHAR)(Buffer + *Length) - Chars;
    memcpy(Name, Prefix, sizeof(Prefix) - sizeof(WCHAR));
    Name += ARRAYSIZE(Prefix) - 1;
    memcpy(Name, Target, wcslen(Target) * sizeof(WCHAR));
    Name += wcslen(Target);
    memcpy(Name, Path + Covers, wcslen(Path + Covers) * sizeof(WCHAR));
    return SMBC_STATUS_STOPPED_ON_SYMLINK;
}
