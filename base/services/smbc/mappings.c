/*
 * PROJECT:         LiberNT SMB client engine
 * FILE:            base/services/smbc/mappings.c
 * PURPOSE:         Drive-letter and device-less mappings: the table, its persistence in the
 *                  registry, the DOS device symlinks and the MAP/UNMAP/GET/LIST control
 *                  commands answered on the ECHO channel.
 *
 *                  A letter mapping is a \??\X: symlink to \??\UNC\server\share (so X:\ goes
 *                  through MUP to the redirector) plus a record; a device-less mapping is the
 *                  record alone. The engine runs as LocalSystem in session 0 and the \?? name
 *                  directory is global here, so one symlink serves every process. csrss
 *                  prepends to an existing link instead of failing, so a MAP that finds any
 *                  foreign link on the letter answers ERROR_ALREADY_ASSIGNED before defining.
 */

/* INCLUDES *****************************************************************/

#include "smbc.h"
#include "mapping_control.h"
#include "mapping_record.h"
#include "mapping_record_codec.h"
#include "servers.h" /* SmbcSharesControl: the channel's SHARES command */
#include "logon.h"
#include "mappings.h"

#include <lmcons.h>
#include <lmuse.h>

/* DEFINES ******************************************************************/

#define SMBC_MAPPINGS_KEY          L"SYSTEM\\SOFTWARE\\LiberNT\\SmbClient\\Mappings"
#define SMBC_MAPPING_TARGET_CHARS  (SMBC_MAPPING_REMOTE_CHARS + 16)
#define SMBC_MAPPING_NO_INDEX      ((ULONG)-1)

/* GLOBALS ******************************************************************/

static SRWLOCK g_MappingsLock = SRWLOCK_INIT;   /* the table and the registry values */
static SRWLOCK g_MappingsDeviceLock = SRWLOCK_INIT;
static HKEY g_MappingsKey;
static SMBC_MAPPING g_Mappings[SMBC_MAPPING_MAX_RECORDS];
static HANDLE g_MappingsDevice = INVALID_HANDLE_VALUE;  /* ours, synchronous: WRITE never waits */

static
VOID
MappingLock(VOID)
{
    AcquireSRWLockExclusive(&g_MappingsLock);
}

static
VOID
MappingUnlock(VOID)
{
    ReleaseSRWLockExclusive(&g_MappingsLock);
}

/* the table **************************************************************************************/

static
BOOL
MappingIsFree(ULONG Index)
{
    return g_Mappings[Index].Local[0] == 0 && g_Mappings[Index].Remote[0] == 0;
}

static
ULONG
MappingFindByLocal(PCWSTR Local)
{
    ULONG Index;

    for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
        if (g_Mappings[Index].Local[0] != 0 && _wcsicmp(g_Mappings[Index].Local, Local) == 0)
            return Index;
    return SMBC_MAPPING_NO_INDEX;
}

/* the device-less record for a remote name */
static
ULONG
MappingFindByRemote(PCWSTR Remote)
{
    ULONG Index;

    for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
        if (g_Mappings[Index].Local[0] == 0 && g_Mappings[Index].Remote[0] != 0 &&
            _wcsicmp(g_Mappings[Index].Remote, Remote) == 0)
            return Index;
    return SMBC_MAPPING_NO_INDEX;
}

static
ULONG
MappingFindFree(VOID)
{
    ULONG Index;

    for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
        if (MappingIsFree(Index))
            return Index;
    return SMBC_MAPPING_NO_INDEX;
}

/* "X:" names the letter's record, "\\\\server\\share" the device-less one */
static
ULONG
MappingFindByName(PCWSTR Name)
{
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS];

    if (SmbcMappingIsLocalName(Name) && Name[0] != 0)
    {
        SmbcMappingNormalizeLocal(Name, Local);
        return MappingFindByLocal(Local);
    }
    if (SmbcMappingIsRemoteName(Name))
    {
        SmbcMappingNormalizeRemote(Name, Remote);
        return MappingFindByRemote(Remote);
    }
    return SMBC_MAPPING_NO_INDEX;
}

/* the symlink ***********************************************************************************/

/* what DefineDosDeviceW(0, L"Z:", L"\\\\server\\share") creates: RtlDosPathNameToNtPathName_U */
static
VOID
MappingFormatTarget(const SMBC_MAPPING *Mapping, WCHAR *Target, ULONG TargetChars)
{
    _snwprintf(Target, TargetChars - 1, L"\\??\\UNC\\%s", Mapping->Remote + 2);
    Target[TargetChars - 1] = 0;
}

/* the first target of the letter's link, when there is one */
static
BOOL
MappingQueryLink(PCWSTR Local, WCHAR *Target, ULONG TargetChars)
{
    Target[0] = 0;
    return QueryDosDeviceW(Local, Target, TargetChars) != 0 && Target[0] != 0;
}

static
BOOL
MappingLinkIsOurs(const SMBC_MAPPING *Mapping)
{
    WCHAR Target[SMBC_MAPPING_TARGET_CHARS], Expected[SMBC_MAPPING_TARGET_CHARS];

    if (!MappingQueryLink(Mapping->Local, Target, ARRAYSIZE(Target)))
        return FALSE;
    MappingFormatTarget(Mapping, Expected, ARRAYSIZE(Expected));
    return _wcsicmp(Target, Expected) == 0;
}

static
BOOL
MappingDefineLink(const SMBC_MAPPING *Mapping)
{
    /* no WM_DEVICECHANGE: the engine has no window station, the shell is not told */
    return DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, Mapping->Local, Mapping->Remote);
}

static
BOOL
MappingRemoveLink(const SMBC_MAPPING *Mapping)
{
    /* exact match: another definition's target on the same letter is never popped */
    return DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE,
                            Mapping->Local, Mapping->Remote);
}

/* makes the link match the record: ERROR_SUCCESS when the letter points at the record's
 * remote name, ERROR_ALREADY_ASSIGNED when a foreign link owns the letter, else the
 * DefineDosDevice error; the record's status follows */
static
DWORD
MappingEstablishLink(SMBC_MAPPING *Mapping)
{
    WCHAR Target[SMBC_MAPPING_TARGET_CHARS];
    DWORD Error;

    if (MappingLinkIsOurs(Mapping))
    {
        Mapping->Status = USE_OK;
        return ERROR_SUCCESS;
    }
    if (MappingQueryLink(Mapping->Local, Target, ARRAYSIZE(Target)))
    {
        Mapping->Status = USE_PAUSED;
        return ERROR_ALREADY_ASSIGNED;
    }
    Error = ERROR_SUCCESS;
    if (MappingDefineLink(Mapping))
        Mapping->Status = USE_OK;
    else
    {
        Error = GetLastError();
        Mapping->Status = USE_PAUSED;
    }
    return Error;
}

/* persistence: one REG_MULTI_SZ value per record, named by the local name or (device-less)
 * by the remote name ******************************************************************************/

static
PCWSTR
MappingValueName(const SMBC_MAPPING *Mapping)
{
    return Mapping->Local[0] != 0 ? Mapping->Local : Mapping->Remote;
}

static
VOID
MappingSave(ULONG Index)
{
    WCHAR Data[SMBC_MAPPING_VALUE_CHARS];
    ULONG Chars;
    LSTATUS Status;

    Chars = SmbcMappingEncode(&g_Mappings[Index], Data, ARRAYSIZE(Data));
    if (Chars == 0)
    {
        SmbcLog("smbc: mapping %ls: record too large to save\n", MappingValueName(&g_Mappings[Index]));
        return;
    }
    Status = RegSetValueExW(g_MappingsKey, MappingValueName(&g_Mappings[Index]), 0, REG_MULTI_SZ,
                            (const BYTE *)Data, Chars * sizeof(WCHAR));
    if (Status != ERROR_SUCCESS)
        SmbcLog("smbc: mapping %ls: save failed with %ld\n", MappingValueName(&g_Mappings[Index]), Status);
}

static
VOID
MappingSaveRemove(const SMBC_MAPPING *Mapping)
{
    LSTATUS Status;

    Status = RegDeleteValueW(g_MappingsKey, MappingValueName(Mapping));
    if (Status != ERROR_SUCCESS)
        SmbcLog("smbc: mapping %ls: delete failed with %ld\n", MappingValueName(Mapping), Status);
}

/* the table from the registry, once; the key is created when missing */
static
VOID
MappingLoadAll(VOID)
{
    WCHAR Name[SMBC_MAPPING_REMOTE_CHARS], Data[SMBC_MAPPING_VALUE_CHARS];
    DWORD Index, NameChars, DataChars, Type;
    LSTATUS Status;
    HKEY Key;
    ULONG Slot;

    if (g_MappingsKey != NULL)
        return;
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, SMBC_MAPPINGS_KEY, 0, NULL, 0, KEY_ALL_ACCESS,
                             NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
    {
        SmbcLog("smbc: mappings: cannot open %ls, error %ld\n", SMBC_MAPPINGS_KEY, Status);
        return;
    }
    g_MappingsKey = Key;

    for (Index = 0; ; Index++)
    {
        NameChars = ARRAYSIZE(Name);
        DataChars = sizeof(Data);
        Status = RegEnumValueW(Key, Index, Name, &NameChars, NULL, &Type, (BYTE *)Data, &DataChars);
        if (Status == ERROR_NO_MORE_ITEMS)
            break;
        if (Status != ERROR_SUCCESS)
        {
            SmbcLog("smbc: mappings: enum failed with %ld after %lu values\n", Status, Index);
            break;
        }
        if (Type != REG_MULTI_SZ || (DataChars % sizeof(WCHAR)) != 0 ||
            DataChars / sizeof(WCHAR) > ARRAYSIZE(Data))
        {
            SmbcLog("smbc: mappings: value %ls ignored (type %lu, %lu bytes)\n", Name, Type, DataChars);
            continue;
        }
        Slot = MappingFindFree();
        if (Slot == SMBC_MAPPING_NO_INDEX)
        {
            SmbcLog("smbc: mappings: table full, value %ls ignored\n", Name);
            break;
        }
        ZeroMemory(&g_Mappings[Slot], sizeof(g_Mappings[Slot]));
        if (!SmbcMappingDecode(Name, Data, DataChars / sizeof(WCHAR), &g_Mappings[Slot]))
        {
            SmbcLog("smbc: mappings: value %ls ignored (malformed record)\n", Name);
            ZeroMemory(&g_Mappings[Slot], sizeof(g_Mappings[Slot]));
        }
    }
}

/* the commands ***********************************************************************************/

/* MAP|<local>|<remote>|<user>|<flags> */
static
DWORD
MappingCommandMap(WCHAR **Fields, ULONG Count, LUID LogonId)
{
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS], Target[SMBC_MAPPING_TARGET_CHARS];
    SMBC_MAPPING *Mapping;
    ULONG Flags, Index;
    DWORD Error;

    if (Count != 5 || !SmbcMappingIsLocalName(Fields[1]) || !SmbcMappingIsRemoteName(Fields[2]) ||
        SmbcMappingStrLen(Fields[3]) >= SMBC_MAPPING_USER_CHARS ||
        !SmbcMappingGetDecimal(Fields[4], &Flags))
        return ERROR_INVALID_PARAMETER;
    SmbcMappingNormalizeLocal(Fields[1], Local);
    SmbcMappingNormalizeRemote(Fields[2], Remote);
    Flags &= SMBC_MAPPING_FLAG_PERSISTENT;

    if (Local[0] == 0)
    {
        /* device-less: the record is the connection; the redirector connects on first use */
        Index = MappingFindByRemote(Remote);
        if (Index == SMBC_MAPPING_NO_INDEX)
        {
            Index = MappingFindFree();
            if (Index == SMBC_MAPPING_NO_INDEX)
                return ERROR_TOO_MANY_NAMES;
        }
        Mapping = &g_Mappings[Index];
        ZeroMemory(Mapping, sizeof(*Mapping));
        SmbcMappingCopy(Mapping->Remote, ARRAYSIZE(Mapping->Remote), Remote);
        SmbcMappingCopy(Mapping->User, ARRAYSIZE(Mapping->User), Fields[3]);
        Mapping->Flags = Flags;
        Mapping->Status = USE_OK;
        Mapping->LogonId = (ULONGLONG)LogonId.LowPart | ((ULONGLONG)LogonId.HighPart << 32);
        MappingSave(Index);
        SmbcLog("smbc: mapping %ls (device-less, user %ls) recorded\n", Mapping->Remote, Mapping->User);
        return ERROR_SUCCESS;
    }

    Index = MappingFindByLocal(Local);
    if (Index != SMBC_MAPPING_NO_INDEX)
    {
        Mapping = &g_Mappings[Index];
        if (_wcsicmp(Mapping->Remote, Remote) != 0)
            return ERROR_ALREADY_ASSIGNED;   /* the letter maps something else */
        SmbcMappingCopy(Mapping->User, ARRAYSIZE(Mapping->User), Fields[3]);
        Mapping->Flags = Flags;
    }
    else
    {
        if (MappingQueryLink(Local, Target, ARRAYSIZE(Target)))
            return ERROR_ALREADY_ASSIGNED;   /* a local volume or a foreign link owns the letter */
        Index = MappingFindFree();
        if (Index == SMBC_MAPPING_NO_INDEX)
            return ERROR_TOO_MANY_NAMES;
        Mapping = &g_Mappings[Index];
        ZeroMemory(Mapping, sizeof(*Mapping));
        SmbcMappingCopy(Mapping->Local, ARRAYSIZE(Mapping->Local), Local);
        SmbcMappingCopy(Mapping->Remote, ARRAYSIZE(Mapping->Remote), Remote);
        SmbcMappingCopy(Mapping->User, ARRAYSIZE(Mapping->User), Fields[3]);
        Mapping->Flags = Flags;
        Mapping->LogonId = (ULONGLONG)LogonId.LowPart | ((ULONGLONG)LogonId.HighPart << 32);
    }

    Error = MappingEstablishLink(Mapping);
    MappingSave(Index);
    SmbcLog("smbc: mapping %ls -> %ls (user %ls): %s, status %lu\n", Local, Remote,
            Mapping->User, Error == ERROR_SUCCESS ? "link defined" : "link not defined", Mapping->Status);
    return Error;
}

/* UNMAP|<name>|<force>: the force flag is accepted and ignored (nothing is held open for
 * the mapping); a foreign link on the letter is left alone */
static
DWORD
MappingCommandUnmap(WCHAR **Fields, ULONG Count)
{
    SMBC_MAPPING *Mapping;
    ULONG Index;

    if (Count != 3)
        return ERROR_INVALID_PARAMETER;
    Index = MappingFindByName(Fields[1]);
    if (Index == SMBC_MAPPING_NO_INDEX)
        return ERROR_NOT_CONNECTED;   /* WN_NOT_CONNECTED */

    Mapping = &g_Mappings[Index];
    if (Mapping->Local[0] != 0 && MappingLinkIsOurs(Mapping) && !MappingRemoveLink(Mapping))
        SmbcLog("smbc: mapping %ls: link removal failed with %lu\n", Mapping->Local, GetLastError());
    MappingSaveRemove(Mapping);
    SmbcLog("smbc: mapping %ls -> %ls removed\n", Mapping->Local, Mapping->Remote);
    ZeroMemory(Mapping, sizeof(*Mapping));
    return ERROR_SUCCESS;
}

/* one record as a reply line: <local>|<remote>|<user>|<flags>|<status>\r\n; 0 when it does not fit */
static
ULONG
MappingFormatLine(const SMBC_MAPPING *Mapping, WCHAR *Text, ULONG TextChars)
{
    int Length;

    Length = _snwprintf(Text, TextChars - 1, L"%s|%s|%s|%lu|%lu" SMBC_CTL_LINE_END,
                        Mapping->Local, Mapping->Remote, Mapping->User, Mapping->Flags, Mapping->Status);
    if (Length < 0 || (ULONG)Length >= TextChars - 1)
        return 0;
    return (ULONG)Length;
}

/* the records from Start while they fit, then NEXT|<index of the first not sent>; the
 * characters written, final NUL included */
static
ULONG
MappingCommandList(WCHAR **Fields, ULONG Count, WCHAR *Reply, ULONG ReplyChars)
{
    WCHAR Line[SMBC_MAPPING_LOCAL_CHARS + SMBC_MAPPING_REMOTE_CHARS + SMBC_MAPPING_USER_CHARS + 32];
    ULONG Start, Index, Used, Length;
    int Written;

    if (Count != 2 || !SmbcMappingGetDecimal(Fields[1], &Start) || Start > SMBC_MAPPING_MAX_RECORDS)
        return 0;
    Used = 0;
    for (Index = Start; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
    {
        if (MappingIsFree(Index))
            continue;
        Length = MappingFormatLine(&g_Mappings[Index], Line, ARRAYSIZE(Line));
        if (Length == 0)
            continue;
        if (Used + Length + 24 >= ReplyChars)
            break;
        CopyMemory(Reply + Used, Line, Length * sizeof(WCHAR));
        Used += Length;
    }
    Written = _snwprintf(Reply + Used, ReplyChars - Used - 1, L"%s|%lu" SMBC_CTL_LINE_END,
                         SMBC_CTL_REPLY_NEXT, Index);
    if (Written < 0)
    {
        Reply[Used] = 0;
        return 0;
    }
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

BOOL
SmbcMappingsIsSlow(const UCHAR *Data, ULONG Length)
{
    static const PCWSTR Commands[] = { SMBC_LOGON_COMMAND, L"SHARES|" };
    ULONG i, Bytes;

    for (i = 0; i < ARRAYSIZE(Commands); i++)
    {
        Bytes = (ULONG)wcslen(Commands[i]) * sizeof(WCHAR);
        if (Length > Bytes && memcmp(Data, Commands[i], Bytes) == 0)
            return TRUE;
    }
    return FALSE;
}

BOOL
SmbcMappingsUseServer(PCWSTR Server, const LUID *LogonId)
{
    ULONGLONG Owner = (ULONGLONG)LogonId->LowPart | ((ULONGLONG)LogonId->HighPart << 32);
    size_t Length = wcslen(Server);
    BOOL Used = FALSE;
    ULONG Index;

    MappingLock();
    MappingLoadAll();
    for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS && !Used; Index++)
        Used = !MappingIsFree(Index) && g_Mappings[Index].LogonId == Owner &&
               _wcsnicmp(g_Mappings[Index].Remote + 2, Server, Length) == 0 &&
               g_Mappings[Index].Remote[2 + Length] == L'\\';
    MappingUnlock();
    return Used;
}

/* the ECHO hook: TRUE when the payload was a control command and its reply was completed;
 * FALSE leaves it to the channel's plain echo */
BOOL
SmbcMappingsControl(PSMB2_UPCALL_HEADER Upcall, PUCHAR Data)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[SMBC_CTL_PAYLOAD_CHARS];
    WCHAR *Fields[6];
    ULONG Length, Count, ReplyChars = 0, ReplyBytes;
    DWORD Error;
    BOOL IsMap, IsUnmap;

    Length = Upcall->Data.Length;
    if (Length < 2 * sizeof(WCHAR) || Length > SMBC_CTL_MAX_PAYLOAD || (Length % sizeof(WCHAR)) != 0)
        return FALSE;
    CopyMemory(Request, Data, Length);
    Request[Length / sizeof(WCHAR) - 1] = 0;

    if (SmbcLogonIsCommand(Request))
    {
        Fields[0] = L"LOGON";
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply),
                                         MappingWin32Error(SmbcLogonCommand(&Upcall->LogonId, Request)));
        SecureZeroMemory(Request, sizeof(Request));
        goto finish;
    }
    Count = SmbcCtlSplit(Request, Fields, ARRAYSIZE(Fields));
    if (Count == 0)
        return FALSE;
    IsMap = _wcsicmp(Fields[0], SMBC_CTL_CMD_MAP) == 0;
    IsUnmap = _wcsicmp(Fields[0], SMBC_CTL_CMD_UNMAP) == 0;
    if (Count == 2 && _wcsicmp(Fields[0], L"SHARES") == 0)
    {
        /* the server's shares as the caller's session knows the server (smbc_console.c), not
         * under the mapping lock: the enumeration takes seconds */
        ReplyChars = SmbcSharesControl(&Upcall->LogonId, Fields[1], Reply, ARRAYSIZE(Reply));
        goto finish;
    }
    if (!IsMap && !IsUnmap && _wcsicmp(Fields[0], SMBC_CTL_CMD_GET) != 0 &&
        _wcsicmp(Fields[0], SMBC_CTL_CMD_LIST) != 0)
        return FALSE;   /* anything else is the channel's echo */

    MappingLock();
    MappingLoadAll();
    if (IsMap || IsUnmap)
    {
        Error = IsMap ? MappingCommandMap(Fields, Count, Upcall->LogonId)
                      : MappingCommandUnmap(Fields, Count);
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), Error);
    }
    else if (_wcsicmp(Fields[0], SMBC_CTL_CMD_GET) == 0)
    {
        ULONG Index = Count == 2 ? MappingFindByName(Fields[1]) : SMBC_MAPPING_NO_INDEX;

        if (Index == SMBC_MAPPING_NO_INDEX)
            ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), ERROR_NOT_CONNECTED);
        else
        {
            ReplyChars = MappingFormatLine(&g_Mappings[Index], Reply, ARRAYSIZE(Reply));
            if (ReplyChars != 0)
                ReplyChars++;
        }
    }
    else
    {
        ReplyChars = MappingCommandList(Fields, Count, Reply, ARRAYSIZE(Reply));
    }
    MappingUnlock();

finish:
    ReplyBytes = ReplyChars * sizeof(WCHAR);
    if (ReplyChars == 0 || ReplyBytes > Upcall->DataCapacity)
    {
        SmbcLog("smbc: mappings: %ls reply does not fit (%lu chars, capacity %lu)\n",
                Fields[0], ReplyChars, Upcall->DataCapacity);
        ReplyChars = MappingFormatStatus(Reply, ARRAYSIZE(Reply), ERROR_INVALID_PARAMETER);
        ReplyBytes = ReplyChars * sizeof(WCHAR);
    }
    CopyMemory(Data, Reply, ReplyBytes);
    SmbcEngineRingAdd(Upcall->Xid, Upcall->Opcode, SMBC_STATUS_SUCCESS, ReplyBytes, "mappings");
    return MappingComplete(Upcall->Xid, Data, ReplyBytes);
}

/* at service start: every letter record gets its link back (decisions D4) */
VOID
SmbcMappingsRestore(VOID)
{
    ULONG Index, Restored = 0, Paused = 0;

    MappingLock();
    MappingLoadAll();
    for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
    {
        if (MappingIsFree(Index) || g_Mappings[Index].Local[0] == 0)
            continue;
        if (MappingEstablishLink(&g_Mappings[Index]) == ERROR_SUCCESS)
            Restored++;
        else
            Paused++;
        MappingSave(Index);
    }
    MappingUnlock();
    SmbcLog("smbc: mappings: %lu link(s) restored, %lu paused\n", Restored, Paused);
}

/* at service stop: the links go, the records stay paused for the next start */
VOID
SmbcMappingsSuspend(VOID)
{
    ULONG Index, Removed = 0;

    MappingLock();
    if (g_MappingsKey != NULL)
    {
        for (Index = 0; Index < SMBC_MAPPING_MAX_RECORDS; Index++)
        {
            if (MappingIsFree(Index) || g_Mappings[Index].Local[0] == 0)
                continue;
            if (MappingLinkIsOurs(&g_Mappings[Index]))
            {
                if (MappingRemoveLink(&g_Mappings[Index]))
                    Removed++;
                else
                    SmbcLog("smbc: mapping %ls: link removal failed with %lu\n",
                            g_Mappings[Index].Local, GetLastError());
            }
            g_Mappings[Index].Status = USE_PAUSED;
            MappingSave(Index);
        }
    }
    MappingUnlock();
    SmbcLog("smbc: mappings: %lu link(s) removed, records kept\n", Removed);
}
