/*
 * PROJECT:         LiberNT SMB client engine
 * FILE:            base/services/smbc/mapping_record.h
 * PURPOSE:         The persisted form of one drive-letter / device-less mapping record.
 *
 * A record is stored as one REG_MULTI_SZ value with exactly four strings
 *     { remote, user, flags, status }
 * under the value name = the local name ("Z:") or, for a device-less record, the remote
 * name ("\\server\share"). The functions here are pure: they touch neither the registry nor the
 * engine, so a host test compiles this header with three typedefs (WCHAR, ULONG, ULONGLONG,
 * BOOL) and checks encode/decode against mutations.
 */

#ifndef _MAPPING_RECORD_H_
#define _MAPPING_RECORD_H_

#define SMBC_MAPPING_LOCAL_CHARS    4       /* "Z:" or L"" */
#define SMBC_MAPPING_REMOTE_CHARS   512     /* \\server\share */
#define SMBC_MAPPING_USER_CHARS     256
#define SMBC_MAPPING_MAX_RECORDS    64

#define SMBC_MAPPING_FLAG_PERSISTENT 0x00000001   /* CONNECT_UPDATE_PROFILE was set */

#ifndef FALSE
#define FALSE 0
#define TRUE  1
#endif

typedef struct _SMBC_MAPPING {
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS];      /* "Z:" in upper case, or L"" when device-less */
    WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS];    /* \\server\share, no trailing backslash */
    WCHAR User[SMBC_MAPPING_USER_CHARS];        /* as given with /user:, or L"" */
    ULONG Flags;                                /* SMBC_MAPPING_FLAG_* */
    ULONG Status;                               /* USE_* */
    ULONGLONG LogonId;                          /* the creator's logon, from the upcall header */
} SMBC_MAPPING, *PSMBC_MAPPING;

/* the REG_MULTI_SZ of one record needs at most this many characters, final NUL included */
#define SMBC_MAPPING_VALUE_CHARS \
    (SMBC_MAPPING_REMOTE_CHARS + SMBC_MAPPING_USER_CHARS + 2 * 11 + 5)

static
ULONG
SmbcMappingStrLen(const WCHAR *Text)
{
    ULONG Length = 0;

    while (Text[Length] != 0)
        Length++;
    return Length;
}

/* copies with the terminator; FALSE when Source does not fit (Dest is still terminated) */
static
BOOL
SmbcMappingCopy(WCHAR *Dest, ULONG DestChars, const WCHAR *Source)
{
    ULONG Length = SmbcMappingStrLen(Source);

    if (Length >= DestChars)
    {
        Dest[0] = 0;
        return FALSE;
    }
    for (Length = 0; Source[Length] != 0; Length++)
        Dest[Length] = Source[Length];
    Dest[Length] = 0;
    return TRUE;
}

static
BOOL
SmbcMappingIsSeparator(WCHAR Char)
{
    return Char == L'\\' || Char == L'/';
}

/* \\server\share: two leading separators, a server, a separator, a share, nothing after it */
static
BOOL
SmbcMappingIsRemoteName(const WCHAR *Text)
{
    ULONG Index;

    if (Text[0] == 0 || !SmbcMappingIsSeparator(Text[0]) || !SmbcMappingIsSeparator(Text[1]))
        return FALSE;
    Index = 2;
    if (Text[Index] == 0 || SmbcMappingIsSeparator(Text[Index]))
        return FALSE;
    while (Text[Index] != 0 && !SmbcMappingIsSeparator(Text[Index]))
    {
        if (Text[Index] < 0x20)
            return FALSE;
        Index++;
    }
    if (Text[Index] == 0)
        return FALSE;
    Index++;
    if (Text[Index] == 0 || SmbcMappingIsSeparator(Text[Index]))
        return FALSE;
    while (Text[Index] != 0)
    {
        if (Text[Index] < 0x20)
            return FALSE;
        Index++;
    }
    return TRUE;
}

/* "", "X", "X:" or "X:\": anything else is not a local name */
static
BOOL
SmbcMappingIsLocalName(const WCHAR *Text)
{
    WCHAR Letter;

    if (Text[0] == 0)
        return TRUE;
    Letter = Text[0];
    if (Letter >= L'a' && Letter <= L'z')
        Letter = (WCHAR)(Letter - L'a' + L'A');
    if (Letter < L'A' || Letter > L'Z')
        return FALSE;
    if (Text[1] == 0)
        return TRUE;
    if (Text[1] != L':')
        return FALSE;
    if (Text[2] == 0)
        return TRUE;
    return Text[2] == L'\\' && Text[3] == 0;
}

/* the canonical form: L"" or L"Z:" */
static
VOID
SmbcMappingNormalizeLocal(const WCHAR *Text, WCHAR Local[SMBC_MAPPING_LOCAL_CHARS])
{
    WCHAR Letter;

    if (Text[0] == 0)
    {
        Local[0] = 0;
        return;
    }
    Letter = Text[0];
    if (Letter >= L'a' && Letter <= L'z')
        Letter = (WCHAR)(Letter - L'a' + L'A');
    Local[0] = Letter;
    Local[1] = L':';
    Local[2] = 0;
}

/* "\\server\share\" -> "\\server\share" (the leading pair stays); a name that does not
 * fit becomes L"" */
static
VOID
SmbcMappingNormalizeRemote(const WCHAR *Text, WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS])
{
    ULONG Length;

    if (!SmbcMappingCopy(Remote, SMBC_MAPPING_REMOTE_CHARS, Text))
        return;
    Length = SmbcMappingStrLen(Remote);
    while (Length > 2 && SmbcMappingIsSeparator(Remote[Length - 1]))
    {
        Remote[Length - 1] = 0;
        Length--;
    }
}

static
BOOL
SmbcMappingGetDecimal(const WCHAR *Text, ULONG *Value)
{
    ULONG Result = 0, Index;

    if (Text[0] == 0)
        return FALSE;
    for (Index = 0; Text[Index] != 0; Index++)
    {
        if (Text[Index] < L'0' || Text[Index] > L'9' || Index >= 10)
            return FALSE;
        if (Result > (0xFFFFFFFF - (ULONG)(Text[Index] - L'0')) / 10)
            return FALSE;
        Result = Result * 10 + (ULONG)(Text[Index] - L'0');
    }
    *Value = Result;
    return TRUE;
}

#endif /* _MAPPING_RECORD_H_ */
