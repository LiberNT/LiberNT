/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connections of every logon to shares, with or without a drive letter, and the control commands on them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * A letter is a DOS device of its logon that points at \Device\LanmanRedirector\;X:<logon>\server\share. A connection
 * lives as long as its logon; HKEY_CURRENT_USER\Network, which mpr keeps, has the ones that come back at the next sign-in.
 */

#include <assert.h>
#include "smbc.h"
#include "mapping_control.h"
#include "mapping_record.h"
#include "servers.h"
#include "logon.h"
#include "session.h"
#include "mappings.h"
#include "letters.h"

#include <lmcons.h>
#include <lmerr.h>
#include <lmuse.h>

#define SMBC_MAPPING_PREFIX        L"\\Device\\LanmanRedirector\\;"
#define SMBC_MAPPING_LOGON_CHARS   16
#define SMBC_MAPPING_TARGET_CHARS  (ARRAYSIZE(SMBC_MAPPING_PREFIX) + 2 + SMBC_MAPPING_LOGON_CHARS + SMBC_MAPPING_REMOTE_CHARS)

static SRWLOCK g_MappingsLock = SRWLOCK_INIT;
static SRWLOCK g_MappingsDeviceLock = SRWLOCK_INIT;
static PSMBC_MAPPING g_Mappings;
static ULONG g_MappingCount, g_MappingCapacity;
static HANDLE g_MappingsDevice = INVALID_HANDLE_VALUE;

static BOOL
MappingSameLogon(const LUID *Left, const LUID *Right)
{
    return Left->LowPart == Right->LowPart && Left->HighPart == Right->HighPart;
}

/* "X:" names the letter's connection, "\\server\share" the one without a letter */
static PSMBC_MAPPING
MappingFind(const LUID *LogonId, PCWSTR Name)
{
    BOOL IsLocal = SmbcMappingIsLocalName(Name) && Name[0] != 0;
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS];
    ULONG i;

    if (IsLocal)
        SmbcMappingNormalizeLocal(Name, Local);
    else
        SmbcMappingNormalizeRemote(Name, Remote);
    for (i = 0; i < g_MappingCount; i++)
    {
        PSMBC_MAPPING Mapping = &g_Mappings[i];

        if (MappingSameLogon(&Mapping->LogonId, LogonId) &&
            (IsLocal ? _wcsicmp(Mapping->Local, Local) == 0
                     : Mapping->Local[0] == 0 && _wcsicmp(Mapping->Remote, Remote) == 0))
            return Mapping;
    }
    return NULL;
}

static PSMBC_MAPPING
MappingAdd(const LUID *LogonId, PCWSTR Local, PCWSTR Remote)
{
    PSMBC_MAPPING Mapping;

    if (g_MappingCount == g_MappingCapacity)
    {
        ULONG Capacity = g_MappingCapacity != 0 ? 2 * g_MappingCapacity : 16;
        PSMBC_MAPPING Grown = realloc(g_Mappings, Capacity * sizeof(*Grown));

        if (Grown == NULL)
            return NULL;
        g_Mappings = Grown;
        g_MappingCapacity = Capacity;
    }
    assert(g_MappingCount < g_MappingCapacity);
    Mapping = &g_Mappings[g_MappingCount++];
    ZeroMemory(Mapping, sizeof(*Mapping));
    SmbcMappingCopy(Mapping->Local, ARRAYSIZE(Mapping->Local), Local);
    SmbcMappingCopy(Mapping->Remote, ARRAYSIZE(Mapping->Remote), Remote);
    Mapping->LogonId = *LogonId;
    return Mapping;
}

static VOID
MappingRemove(PSMBC_MAPPING Mapping)
{
    ULONG Index = (ULONG)(Mapping - g_Mappings);

    assert(Index < g_MappingCount);
    g_MappingCount--;
    memmove(Mapping, Mapping + 1, (g_MappingCount - Index) * sizeof(*Mapping));
}

static VOID
MappingFormatTarget(const SMBC_MAPPING *Mapping, WCHAR Target[SMBC_MAPPING_TARGET_CHARS])
{
    _snwprintf(Target, SMBC_MAPPING_TARGET_CHARS - 1, SMBC_MAPPING_PREFIX L"%s%08x%08x%s", Mapping->Local,
               Mapping->LogonId.HighPart, Mapping->LogonId.LowPart, Mapping->Remote + 1);
    Target[SMBC_MAPPING_TARGET_CHARS - 1] = 0;
}

/* the logon and the remote name of a letter's target; FALSE when the letter is not a connection */
static BOOL
MappingParseTarget(PCWSTR Local, PCWSTR Target, LUID *LogonId, WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS])
{
    const ULONG Prefix = ARRAYSIZE(SMBC_MAPPING_PREFIX) - 1;
    ULONG High, Low;
    PCWSTR Rest;

    if (_wcsnicmp(Target, SMBC_MAPPING_PREFIX, Prefix) != 0 || _wcsnicmp(Target + Prefix, Local, 2) != 0 ||
        !SmbcMappingGetHexadecimal(Target + Prefix + 2, &High) || !SmbcMappingGetHexadecimal(Target + Prefix + 10, &Low))
        return FALSE;
    Rest = Target + Prefix + 2 + SMBC_MAPPING_LOGON_CHARS;
    if (Rest[0] != L'\\' || wcslen(Rest) + 1 >= SMBC_MAPPING_REMOTE_CHARS)
        return FALSE;
    Remote[0] = L'\\';
    wcscpy(Remote + 1, Rest);
    LogonId->HighPart = (LONG)High;
    LogonId->LowPart = Low;
    return SmbcMappingIsRemoteName(Remote);
}

/* \\server\share out of \\server\share\folder */
static VOID
MappingShareOf(PCWSTR Remote, WCHAR Share[SMBC_MAPPING_REMOTE_CHARS])
{
    ULONG i, Separators = 0;

    for (i = 0; Remote[i] != 0; i++)
    {
        if (SmbcMappingIsSeparator(Remote[i]) && ++Separators == 4)
            break;
        Share[i] = Remote[i];
    }
    Share[i] = 0;
}

/* MAP|<local>|<remote>|<user>|<flags> */
static DWORD
MappingCommandMap(WCHAR **Fields, ULONG Count, const LUID *LogonId)
{
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS], Target[SMBC_MAPPING_TARGET_CHARS];
    PSMBC_MAPPING Mapping;
    ULONG Flags;
    DWORD Error;

    if (Count != 5 || !SmbcMappingIsLocalName(Fields[1]) || !SmbcMappingIsRemoteName(Fields[2]) ||
        wcslen(Fields[3]) >= SMBC_MAPPING_USER_CHARS || !SmbcMappingGetDecimal(Fields[4], &Flags))
        return ERROR_INVALID_PARAMETER;
    SmbcMappingNormalizeLocal(Fields[1], Local);
    SmbcMappingNormalizeRemote(Fields[2], Remote);
    if (Remote[0] == 0)
        return ERROR_INVALID_PARAMETER;

    if (Local[0] != 0 && SmbcLetterIsUsed(LogonId, Local))
        return ERROR_ALREADY_ASSIGNED;
    Mapping = MappingFind(LogonId, Local[0] != 0 ? Local : Remote);
    if (Mapping != NULL && Local[0] != 0)
    {
        /* its link was taken away by somebody else */
        MappingRemove(Mapping);
        Mapping = NULL;
    }
    if (Mapping == NULL)
        Mapping = MappingAdd(LogonId, Local, Remote);
    if (Mapping == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (Fields[3][0] != 0)
        SmbcMappingCopy(Mapping->User, ARRAYSIZE(Mapping->User), Fields[3]);
    Mapping->Flags = Flags & SMBC_MAPPING_FLAG_PERSISTENT;
    if (Local[0] != 0)
    {
        MappingFormatTarget(Mapping, Target);
        Error = SmbcLetterDefine(LogonId, Local, Target);
        if (Error != ERROR_SUCCESS)
        {
            MappingRemove(Mapping);
            return Error;
        }
    }
    SmbcLog("smbc: mapping %ls -> %ls (user %ls)\n", Local, Remote, Fields[3]);
    return ERROR_SUCCESS;
}

/* UNMAP|<name>|<force>: files opened by their network name outlive every connection to the share */
static DWORD
MappingCommandUnmap(WCHAR **Fields, ULONG Count, const LUID *LogonId, WCHAR *Revoke)
{
    WCHAR Target[SMBC_MAPPING_TARGET_CHARS];
    PSMBC_MAPPING Mapping;
    ULONG Force;
    DWORD Error;

    if (Count != 3 || !SmbcMappingGetDecimal(Fields[2], &Force))
        return ERROR_INVALID_PARAMETER;
    Mapping = MappingFind(LogonId, Fields[1]);
    if (Mapping == NULL)
        return ERROR_NOT_CONNECTED;
    if (Mapping->Local[0] != 0)
    {
        if (SmbcOpensCount(LogonId, Mapping->Local[0]) != 0)
        {
            if (!Force)
                return NERR_OpenFiles;
            *Revoke = Mapping->Local[0];
        }
        MappingFormatTarget(Mapping, Target);
        Error = SmbcLetterRemove(LogonId, Mapping->Local, Target);
        if (Error != ERROR_SUCCESS)
            SmbcLog("smbc: mapping %ls: link removal failed with %lu\n", Mapping->Local, Error);
    }
    SmbcLog("smbc: mapping %ls -> %ls removed\n", Mapping->Local, Mapping->Remote);
    MappingRemove(Mapping);
    return ERROR_SUCCESS;
}

/* <local>|<remote>|<user>|<flags>|<status>|<opens>|<connections>\r\n: the last two are of the share, however reached */
static ULONG
MappingFormatLine(const SMBC_MAPPING *Mapping, WCHAR *Text, ULONG TextChars)
{
    WCHAR Share[SMBC_MAPPING_REMOTE_CHARS], Other[SMBC_MAPPING_REMOTE_CHARS];
    ULONG i, Connections = 0;
    int Length;

    MappingShareOf(Mapping->Remote, Share);
    for (i = 0; i < g_MappingCount; i++)
    {
        MappingShareOf(g_Mappings[i].Remote, Other);
        if (MappingSameLogon(&g_Mappings[i].LogonId, &Mapping->LogonId) && _wcsicmp(Share, Other) == 0)
            Connections++;
    }
    assert(Connections != 0);
    Length = _snwprintf(Text, TextChars - 1, L"%s|%s|%s|%u|%u|%u|%u" SMBC_CTL_LINE_END, Mapping->Local, Mapping->Remote,
                        Mapping->User, Mapping->Flags,
                        SmbcSessionIsConnected(Share, &Mapping->LogonId) ? USE_OK : USE_DISCONN,
                        SmbcFilesCount(&Mapping->LogonId, Share), Connections);
    if (Length < 0 || (ULONG)Length >= TextChars - 1)
        return 0;
    return (ULONG)Length;
}

/* the caller's connections from Start on while they fit, then NEXT|<the first not sent> */
static ULONG
MappingCommandList(WCHAR **Fields, ULONG Count, const LUID *LogonId, WCHAR *Reply, ULONG ReplyChars)
{
    WCHAR Line[SMBC_MAPPING_LINE_CHARS];
    ULONG Start, i, Index = 0, Used = 0, Length;
    int Written;

    if (Count != 2 || !SmbcMappingGetDecimal(Fields[1], &Start))
        return 0;
    for (i = 0; i < g_MappingCount; i++)
    {
        if (!MappingSameLogon(&g_Mappings[i].LogonId, LogonId))
            continue;
        if (Index < Start)
        {
            Index++;
            continue;
        }
        Length = MappingFormatLine(&g_Mappings[i], Line, ARRAYSIZE(Line));
        assert(Length != 0);
        if (Used + Length + 24 >= ReplyChars)
            break;
        CopyMemory(Reply + Used, Line, Length * sizeof(WCHAR));
        Used += Length;
        Index++;
    }
    Written = _snwprintf(Reply + Used, ReplyChars - Used - 1, L"%s|%u" SMBC_CTL_LINE_END, SMBC_CTL_REPLY_NEXT, Index);
    if (Written < 0)
        return 0;
    Used += (ULONG)Written;
    Reply[Used] = 0;
    return Used + 1;
}

/* the completion goes out on a handle of our own: the reader's handle is busy in READ */
static
BOOL
MappingComplete(ULONGLONG Xid, const VOID *Data, ULONG DataLength)
{
    PSMB2_COMPLETION Completion;
    PUCHAR Buffer;
    DWORD Written = 0;
    BOOL Ok;

    AcquireSRWLockExclusive(&g_MappingsDeviceLock);
    if (g_MappingsDevice == INVALID_HANDLE_VALUE)
        g_MappingsDevice = CreateFileW(SMB2_RDR_USER_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ReleaseSRWLockExclusive(&g_MappingsDeviceLock);
    if (g_MappingsDevice == INVALID_HANDLE_VALUE)
    {
        SmbcLog("smbc: mappings: cannot open %s, error %lu\n", SMB2_RDR_USER_DEVICE_NAME_A, GetLastError());
        return FALSE;
    }

    Buffer = malloc(sizeof(SMB2_COMPLETION) + DataLength);
    if (Buffer == NULL)
        return FALSE;
    Completion = (PSMB2_COMPLETION)Buffer;
    RtlZeroMemory(Completion, sizeof(SMB2_COMPLETION));
    Completion->Size = sizeof(SMB2_COMPLETION) + DataLength;
    Completion->Version = SMB2_RDR_PROTOCOL_VERSION;
    Completion->Xid = Xid;
    Completion->Status = SMBC_STATUS_SUCCESS;
    Completion->Information = DataLength;
    Completion->Data.Offset = sizeof(SMB2_COMPLETION);
    Completion->Data.Length = DataLength;
    if (DataLength != 0)
        memcpy(Completion + 1, Data, DataLength);
    Ok = DeviceIoControl(g_MappingsDevice, IOCTL_SMB2_WRITE, Buffer, Completion->Size, NULL, 0, &Written, NULL);
    if (!Ok)
        SmbcLog("smbc: mappings: WRITE xid %I64u failed with %lu\n", Xid, GetLastError());
    free(Buffer);
    return Ok;
}

static
ULONG
MappingFormatStatus(WCHAR *Reply, ULONG ReplyChars, DWORD Error)
{
    int Length;

    Length = _snwprintf(Reply, ReplyChars - 1, L"%s|%u" SMBC_CTL_LINE_END,
                        Error == ERROR_SUCCESS ? SMBC_CTL_REPLY_OK : SMBC_CTL_REPLY_ERR, Error);
    if (Length < 0)
    {
        Reply[0] = 0;
        return 1;
    }
    return (ULONG)Length + 1;
}

static
DWORD
MappingWin32Error(NTSTATUS Status)
{
    return Status == (NTSTATUS)SMBC_STATUS_BAD_USER_NAME ? ERROR_BAD_USERNAME : RtlNtStatusToDosError(Status);
}

static
ULONG
MappingCommandTraffic(WCHAR **Fields, ULONG Count, const LUID *LogonId, WCHAR *Reply, ULONG ReplyChars)
{
    ULONGLONG Received, Sent;
    int Length;

    if (Count != 2)
        return MappingFormatStatus(Reply, ReplyChars, ERROR_INVALID_PARAMETER);
    if (!SmbcSessionTraffic(Fields[1], LogonId, &Received, &Sent))
        return MappingFormatStatus(Reply, ReplyChars, ERROR_NOT_CONNECTED);
    Length = _snwprintf(Reply, ReplyChars - 1, SMBC_CTL_CMD_TRAFFIC L"|%I64u|%I64u" SMBC_CTL_LINE_END, Received, Sent);
    return Length < 0 ? 0 : (ULONG)Length + 1;
}

static
ULONG
MappingCommandAccount(WCHAR **Fields, ULONG Count, const LUID *LogonId, WCHAR *Reply, ULONG ReplyChars)
{
    WCHAR Account[SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_USER + 2];
    int Length;

    if (Count != 2)
        return MappingFormatStatus(Reply, ReplyChars, ERROR_INVALID_PARAMETER);
    if (!SmbcSessionAccount(Fields[1], LogonId, Account, ARRAYSIZE(Account)))
        return MappingFormatStatus(Reply, ReplyChars, ERROR_NOT_CONNECTED);
    Length = _snwprintf(Reply, ReplyChars - 1, SMBC_CTL_CMD_ACCOUNT L"|%s" SMBC_CTL_LINE_END, Account);
    return Length < 0 ? 0 : (ULONG)Length + 1;
}

/* the commands that talk to a server, which the reader loop leaves to a worker */
BOOL
SmbcMappingsIsSlow(const UCHAR *Data, ULONG Length)
{
    static const PCWSTR Commands[] = { SMBC_LOGON_COMMAND, SMBC_LOGON_CHECK_COMMAND, L"SHARES|", SMBC_CTL_CMD_UNMAP L"|",
                                       SMBC_CTL_CMD_ACCOUNT L"|", SMBC_CTL_CMD_SEARCH };
    ULONG i, Bytes;

    for (i = 0; i < ARRAYSIZE(Commands); i++)
    {
        Bytes = (ULONG)wcslen(Commands[i]) * sizeof(WCHAR);
        if (Length > Bytes && _wcsnicmp((PCWSTR)Data, Commands[i], Bytes / sizeof(WCHAR)) == 0)
            return TRUE;
    }
    return FALSE;
}

/* the letters went away with the logon, whose number is not used again */
VOID
SmbcMappingsTend(VOID)
{
    BOOL Ended = FALSE;
    LUID LogonId;
    ULONG i = 0;

    for (;;)
    {
        AcquireSRWLockExclusive(&g_MappingsLock);
        while (Ended && i < g_MappingCount && MappingSameLogon(&g_Mappings[i].LogonId, &LogonId))
            MappingRemove(&g_Mappings[i]);
        if (!Ended)
            while (i < g_MappingCount && i != 0 && MappingSameLogon(&g_Mappings[i].LogonId, &LogonId))
                i++;
        if (i >= g_MappingCount)
            break;
        LogonId = g_Mappings[i].LogonId;
        ReleaseSRWLockExclusive(&g_MappingsLock);
        Ended = SmbcStoreLogonEnded(&LogonId);
        if (!Ended)
            i++;
    }
    ReleaseSRWLockExclusive(&g_MappingsLock);
}

BOOL
SmbcMappingsUseServer(PCWSTR Server, const LUID *LogonId)
{
    size_t Length = wcslen(Server);
    BOOL Used = FALSE;
    ULONG i;

    AcquireSRWLockExclusive(&g_MappingsLock);
    for (i = 0; i < g_MappingCount && !Used; i++)
        Used = MappingSameLogon(&g_Mappings[i].LogonId, LogonId) &&
               _wcsnicmp(g_Mappings[i].Remote + 2, Server, Length) == 0 &&
               SmbcMappingIsSeparator(g_Mappings[i].Remote[2 + Length]);
    ReleaseSRWLockExclusive(&g_MappingsLock);
    return Used;
}

/* What programs left in mapped files of the drive reaches the server first. The writes come back to the engine as
 * upcalls, so nothing is held here, and the handle of the completions stays free. */
static VOID
MappingFlushDrive(const LUID *LogonId, WCHAR Drive)
{
    SMB2_FLUSH_REQUEST Request = { sizeof(Request), Drive, *LogonId };
    HANDLE Device;
    DWORD Returned;

    Device = CreateFileW(SMB2_RDR_USER_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
    {
        SmbcLog("smbc: mappings: the files of %c: are not written, error %lu\n", (char)Drive, GetLastError());
        return;
    }
    if (!DeviceIoControl(Device, IOCTL_SMB2_FLUSH, &Request, sizeof(Request), NULL, 0, &Returned, NULL))
        SmbcLog("smbc: mappings: the files of %c: are not written, error %lu\n", (char)Drive, GetLastError());
    CloseHandle(Device);
}

/* TRUE when the payload was a command, which is completed; the plain echo of the channel has everything else */
BOOL
SmbcMappingsControl(PSMB2_UPCALL_HEADER Upcall, PUCHAR Data)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[SMBC_CTL_PAYLOAD_CHARS];
    ULONG Length = Upcall->Data.Length, Count, Start = 0, ReplyChars = 0, ReplyBytes;
    PSMBC_MAPPING Mapping;
    WCHAR *Fields[6], Revoke = 0;

    if (Length < 2 * sizeof(WCHAR) || Length > SMBC_CTL_MAX_PAYLOAD || (Length % sizeof(WCHAR)) != 0)
        return FALSE;
    CopyMemory(Request, Data, Length);
    Request[Length / sizeof(WCHAR) - 1] = 0;

    if (SmbcLogonIsCommand(Request))
    {
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply),
                                         MappingWin32Error(SmbcLogonCommand(&Upcall->LogonId, Request)));
        SecureZeroMemory(Request, sizeof(Request));
        Fields[0] = L"LOGON";
        goto finish;
    }
    Count = SmbcCtlSplit(Request, Fields, ARRAYSIZE(Fields));
    if (_wcsicmp(Fields[0], L"SHARES") == 0 && (Count == 2 || Count == 3))
    {
        if (Count == 3 && !SmbcMappingGetDecimal(Fields[2], &Start))
            ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), ERROR_INVALID_PARAMETER);
        else
            ReplyChars = SmbcSharesControl(&Upcall->LogonId, Fields[1], Start, Reply, ARRAYSIZE(Reply));
        goto finish;
    }

    if (_wcsicmp(Fields[0], SMBC_CTL_CMD_SEARCH) == 0 && Count == 1)
    {
        SmbcDiscoverySearch();
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), NO_ERROR);
        goto finish;
    }

    if (_wcsicmp(Fields[0], SMBC_CTL_CMD_ACCOUNT) == 0)
    {
        ReplyChars = MappingCommandAccount(Fields, Count, &Upcall->LogonId, Reply, ARRAYSIZE(Reply));
        goto finish;
    }

    if (_wcsicmp(Fields[0], SMBC_CTL_CMD_TRAFFIC) == 0)
    {
        ReplyChars = MappingCommandTraffic(Fields, Count, &Upcall->LogonId, Reply, ARRAYSIZE(Reply));
        goto finish;
    }

    AcquireSRWLockExclusive(&g_MappingsLock);
    if (_wcsicmp(Fields[0], SMBC_CTL_CMD_MAP) == 0)
    {
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), MappingCommandMap(Fields, Count, &Upcall->LogonId));
    }
    else if (_wcsicmp(Fields[0], SMBC_CTL_CMD_UNMAP) == 0)
    {
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply),
                                         MappingCommandUnmap(Fields, Count, &Upcall->LogonId, &Revoke));
    }
    else if (_wcsicmp(Fields[0], SMBC_CTL_CMD_GET) == 0)
    {
        Mapping = Count == 2 ? MappingFind(&Upcall->LogonId, Fields[1]) : NULL;
        if (Mapping == NULL)
            ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), ERROR_NOT_CONNECTED);
        else
            ReplyChars = MappingFormatLine(Mapping, Reply, ARRAYSIZE(Reply)) + 1;
    }
    else if (_wcsicmp(Fields[0], SMBC_CTL_CMD_LIST) == 0)
    {
        ReplyChars = MappingCommandList(Fields, Count, &Upcall->LogonId, Reply, ARRAYSIZE(Reply));
    }
    else
    {
        ReleaseSRWLockExclusive(&g_MappingsLock);
        return FALSE;
    }
    ReleaseSRWLockExclusive(&g_MappingsLock);
    if (Revoke != 0)
    {
        MappingFlushDrive(&Upcall->LogonId, Revoke);
        SmbcOpensRevoke(&Upcall->LogonId, Revoke);
    }

finish:
    ReplyBytes = ReplyChars * sizeof(WCHAR);
    if (ReplyChars == 0 || ReplyBytes > Upcall->DataCapacity)
    {
        SmbcLog("smbc: mappings: %ls reply does not fit (%lu chars, capacity %lu)\n", Fields[0], ReplyChars,
                Upcall->DataCapacity);
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), ERROR_INVALID_PARAMETER);
        ReplyBytes = ReplyChars * sizeof(WCHAR);
    }
    CopyMemory(Data, Reply, ReplyBytes);
    SmbcEngineRingAdd(Upcall, SMBC_STATUS_SUCCESS, ReplyBytes, "mappings");
    return MappingComplete(Upcall->Xid, Data, ReplyBytes);
}

/* a logon writes to its own DOS devices: a target that names another logon is not a connection of the engine */
static VOID
MappingTakeOver(const LUID *LogonId, PCWSTR Local, PCWSTR Target)
{
    WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS];
    LUID Named;

    if (MappingParseTarget(Local, Target, &Named, Remote) && MappingSameLogon(&Named, LogonId) &&
        MappingFind(LogonId, Local) == NULL && MappingAdd(LogonId, Local, Remote) != NULL)
        SmbcLog("smbc: mapping %ls -> %ls taken over\n", Local, Remote);
}

/* the letters outlive an engine that ended: the new one takes them over */
VOID
SmbcMappingsRestore(VOID)
{
    AcquireSRWLockExclusive(&g_MappingsLock);
    SmbcLettersEnumerate(MappingTakeOver);
    ReleaseSRWLockExclusive(&g_MappingsLock);
}
