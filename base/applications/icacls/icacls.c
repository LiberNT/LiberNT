/*
 * PROJECT:     LiberNT icacls utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows, edits, saves and restores the access control lists of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <assert.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <aclapi.h>
#include <sddl.h>
#include <wine/list.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

#include <conutils.h>

#include "resource.h"

#define CLASS_FLAGS (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)
#define EXPLICIT_FLAGS (CLASS_FLAGS | NO_PROPAGATE_INHERIT_ACE | INHERIT_ONLY_ACE)

#define MODIFY_RIGHTS (FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE)
#define WRITE_RIGHTS (FILE_GENERIC_WRITE & ~READ_CONTROL)

typedef enum _VERB
{
    VerbDisplay,
    VerbModify,
    VerbVerify,
    VerbReset,
    VerbSave,
    VerbRestore,
    VerbFindSid,
    VerbSetOwner
} VERB;

typedef enum _EDIT_KIND
{
    EditGrant,
    EditGrantReplace,
    EditDeny,
    EditRemove,
    EditRemoveGrant,
    EditRemoveDeny
} EDIT_KIND;

typedef struct _EDIT
{
    struct list Entry;
    EDIT_KIND Kind;
    PWSTR Name;
    PSID Sid;
    BYTE Flags;
    ACCESS_MASK Mask;
} EDIT, *PEDIT;

typedef struct _SUBSTITUTE
{
    struct list Entry;
    PWSTR OldName;
    PWSTR NewName;
    PSID OldSid;
    PSID NewSid;
} SUBSTITUTE, *PSUBSTITUTE;

typedef struct _SUBDIRECTORY
{
    struct list Entry;
    BOOL Matched;
    WCHAR Path[ANYSIZE_ARRAY];
} SUBDIRECTORY, *PSUBDIRECTORY;

typedef struct _ACE_ENTRY
{
    struct list Entry;
    PACE_HEADER Ace;
} ACE_ENTRY, *PACE_ENTRY;

typedef struct _RIGHT
{
    PCWSTR Name;
    ACCESS_MASK Mask;
} RIGHT;

static const RIGHT SimpleRights[] =
{
    { L"RX", FILE_GENERIC_READ | FILE_GENERIC_EXECUTE },
    { L"F", FILE_ALL_ACCESS },
    { L"M", MODIFY_RIGHTS },
    { L"R", FILE_GENERIC_READ },
    { L"W", WRITE_RIGHTS },
    { L"D", DELETE | SYNCHRONIZE },
};

static const RIGHT SpecificRights[] =
{
    { L"DE", DELETE },
    { L"RC", READ_CONTROL },
    { L"WDAC", WRITE_DAC },
    { L"WO", WRITE_OWNER },
    { L"S", SYNCHRONIZE },
    { L"AS", ACCESS_SYSTEM_SECURITY },
    { L"MA", MAXIMUM_ALLOWED },
    { L"GR", GENERIC_READ },
    { L"GW", GENERIC_WRITE },
    { L"GE", GENERIC_EXECUTE },
    { L"GA", GENERIC_ALL },
    { L"RD", FILE_READ_DATA },
    { L"WD", FILE_WRITE_DATA },
    { L"AD", FILE_APPEND_DATA },
    { L"REA", FILE_READ_EA },
    { L"WEA", FILE_WRITE_EA },
    { L"X", FILE_EXECUTE },
    { L"DC", FILE_DELETE_CHILD },
    { L"RA", FILE_READ_ATTRIBUTES },
    { L"WA", FILE_WRITE_ATTRIBUTES },
};

static const RIGHT ShownRights[] =
{
    { L"F", FILE_ALL_ACCESS },
    { L"M", MODIFY_RIGHTS },
    { L"RX", FILE_GENERIC_READ | FILE_GENERIC_EXECUTE },
    { L"R", FILE_GENERIC_READ },
    { L"W", WRITE_RIGHTS },
    { L"D", DELETE | SYNCHRONIZE },
    { L"DE", DELETE },
    { L"Rc", READ_CONTROL },
    { L"WDAC", WRITE_DAC },
    { L"WO", WRITE_OWNER },
    { L"S", SYNCHRONIZE },
    { L"AS", ACCESS_SYSTEM_SECURITY },
    { L"MA", MAXIMUM_ALLOWED },
    { L"RD", FILE_READ_DATA },
    { L"WD", FILE_WRITE_DATA },
    { L"AD", FILE_APPEND_DATA },
    { L"REA", FILE_READ_EA },
    { L"WEA", FILE_WRITE_EA },
    { L"X", FILE_EXECUTE },
    { L"DC", FILE_DELETE_CHILD },
    { L"RA", FILE_READ_ATTRIBUTES },
    { L"WA", FILE_WRITE_ATTRIBUTES },
};

static const struct
{
    PCWSTR Name;
    BYTE Flag;
} InheritFlags[] =
{
    { L"(OI)", OBJECT_INHERIT_ACE },
    { L"(CI)", CONTAINER_INHERIT_ACE },
    { L"(NP)", NO_PROPAGATE_INHERIT_ACE },
    { L"(IO)", INHERIT_ONLY_ACE },
};

static struct list Edits = LIST_INIT(Edits);
static struct list Substitutes = LIST_INIT(Substitutes);
static VERB Verb = VerbDisplay;
static BOOL Recurse, KeepGoing, NoFollow, Quiet, SidFound, Stopped;
static WCHAR Inheritance;
static PWSTR VerbArgument;
static PWSTR *LevelNames;
static int LevelCount;
static PSID VerbSid, LevelSid;
static BYTE LevelFlags;
static HANDLE SaveFile = INVALID_HANDLE_VALUE;
static DWORD Succeeded, Failed, ExitCode;

static VOID
PrintSystemError(PCWSTR Name, DWORD Error)
{
    if (Name)
    {
        ConPuts(StdErr, Name);
        ConPuts(StdErr, L": ");
    }
    ConMsgPuts(StdErr, FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, LANG_USER_DEFAULT);
}

static PVOID
Allocate(SIZE_T Size)
{
    PVOID Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);

    if (!Buffer)
    {
        PrintSystemError(NULL, ERROR_NOT_ENOUGH_MEMORY);
        ExitProcess(ERROR_NOT_ENOUGH_MEMORY);
    }
    return Buffer;
}

static VOID
Release(PVOID Buffer)
{
    if (Buffer)
        HeapFree(GetProcessHeap(), 0, Buffer);
}

static VOID
PrintUsage(VOID)
{
    ConResPuts(StdOut, IDS_USAGE);
    ConResPuts(StdOut, IDS_USAGE_EDIT);
    ConResPuts(StdOut, IDS_USAGE_RIGHTS);
}

static BOOL
IsSeparator(WCHAR Character)
{
    return Character == L'\\' || Character == L'/' || Character == L':';
}

static PWSTR
JoinPath(PCWSTR Directory, SIZE_T DirectoryLength, PCWSTR Name)
{
    SIZE_T NameLength = wcslen(Name);
    BOOL Separator = DirectoryLength && !IsSeparator(Directory[DirectoryLength - 1]);
    PWSTR Path = Allocate((DirectoryLength + Separator + NameLength + 1) * sizeof(WCHAR));

    CopyMemory(Path, Directory, DirectoryLength * sizeof(WCHAR));
    if (Separator)
        Path[DirectoryLength] = L'\\';
    CopyMemory(Path + DirectoryLength + Separator, Name, NameLength * sizeof(WCHAR));
    return Path;
}

static SIZE_T
GetDirectoryLength(PCWSTR Path)
{
    SIZE_T Length = wcslen(Path);

    while (Length && !IsSeparator(Path[Length - 1]))
        Length--;
    return Length;
}

static VOID
StopOnError(DWORD Error)
{
    if (KeepGoing)
        return;
    if (!ExitCode)
        ExitCode = Error;
    Stopped = TRUE;
}

static VOID
CountFile(PCWSTR Path, DWORD Error)
{
    if (Error == ERROR_SUCCESS)
    {
        Succeeded++;
        return;
    }
    Failed++;
    PrintSystemError(Path, Error);
    StopOnError(Error);
}

static VOID
PrintProcessed(PCWSTR Path)
{
    if (!Quiet)
        ConResPrintf(StdOut, IDS_PROCESSED, Path);
}

static int
InvalidParameter(PCWSTR Parameter)
{
    ConResPrintf(StdErr, IDS_INVALID_PARAMETER, Parameter);
    return ERROR_INVALID_PARAMETER;
}

static BOOL
ParseSpecificRight(PCWSTR Text, SIZE_T Length, PACCESS_MASK Mask)
{
    ULONG i;

    for (i = 0; i < _countof(SpecificRights); i++)
    {
        if (wcslen(SpecificRights[i].Name) == Length && !_wcsnicmp(Text, SpecificRights[i].Name, Length))
        {
            *Mask |= SpecificRights[i].Mask;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
ParseSimpleRights(PCWSTR Text, SIZE_T Length, PACCESS_MASK Mask)
{
    SIZE_T NameLength = 0;
    ULONG i;

    if (!Length)
        return FALSE;
    while (Length)
    {
        for (i = 0; i < _countof(SimpleRights); i++)
        {
            NameLength = wcslen(SimpleRights[i].Name);
            if (NameLength <= Length && !_wcsnicmp(Text, SimpleRights[i].Name, NameLength))
                break;
        }
        if (i == _countof(SimpleRights))
            return FALSE;
        *Mask |= SimpleRights[i].Mask;
        Text += NameLength;
        Length -= NameLength;
    }
    return TRUE;
}

static PCWSTR
ParseInheritFlags(PCWSTR Text, PBYTE Flags)
{
    ULONG i = 0;

    while (i < _countof(InheritFlags))
    {
        if (_wcsnicmp(Text, InheritFlags[i].Name, wcslen(InheritFlags[i].Name)))
        {
            i++;
            continue;
        }
        *Flags |= InheritFlags[i].Flag;
        Text += wcslen(InheritFlags[i].Name);
        i = 0;
    }
    return Text;
}

static BOOL
ParseRights(PCWSTR Text, PBYTE Flags, PACCESS_MASK Mask)
{
    SIZE_T Length;

    *Flags = 0;
    *Mask = 0;
    Text = ParseInheritFlags(Text, Flags);
    if (*Text != L'(')
        return ParseSimpleRights(Text, wcslen(Text), Mask);

    do
    {
        Text++;
        Length = wcscspn(Text, L",()");
        if (!ParseSpecificRight(Text, Length, Mask) && !ParseSimpleRights(Text, Length, Mask))
            return FALSE;
        Text += Length;
    } while (*Text == L',');
    return Text[0] == L')' && !Text[1];
}

static PSID
FindSid(PCWSTR Name)
{
    WCHAR Account[256], Domain[256];
    DWORD SidLength = SECURITY_MAX_SID_SIZE, AccountLength = _countof(Account), DomainLength = _countof(Domain);
    SID_NAME_USE Use;
    PSID Sid = Allocate(SidLength), Parsed;
    DWORD Error;
    BOOL Found;

    if (Name[0] == L'*')
    {
        Found = ConvertStringSidToSidW(Name + 1, &Parsed);
        if (Found)
        {
            Found = CopySid(SidLength, Sid, Parsed) &&
                    LookupAccountSidW(NULL, Sid, Account, &AccountLength, Domain, &DomainLength, &Use);
            LocalFree(Parsed);
        }
    }
    else
    {
        Found = LookupAccountNameW(NULL, Name, Sid, &SidLength, Domain, &DomainLength, &Use);
    }
    if (Found)
        return Sid;
    Error = GetLastError();
    Release(Sid);
    SetLastError(Error);
    return NULL;
}

static BOOL
IsRightsEdit(EDIT_KIND Kind)
{
    return Kind == EditGrant || Kind == EditGrantReplace || Kind == EditDeny;
}

static BOOL
AddEdit(EDIT_KIND Kind, PWSTR Argument)
{
    PEDIT Edit = Allocate(sizeof(*Edit));
    PWSTR Rights;

    Edit->Kind = Kind;
    Edit->Name = Argument;
    if (IsRightsEdit(Kind))
    {
        Rights = wcsrchr(Argument, L':');
        if (!Rights || !ParseRights(Rights + 1, &Edit->Flags, &Edit->Mask))
        {
            Release(Edit);
            return FALSE;
        }
        *Rights = UNICODE_NULL;
    }
    list_add_tail(&Edits, &Edit->Entry);
    return TRUE;
}

static VOID
MapRights(PACCESS_MASK Mask)
{
    GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };

    MapGenericMask(Mask, &Mapping);
    assert(!(*Mask & (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)));
}

static BOOL
IsObjectAce(PACE_HEADER Ace)
{
    return Ace->AceType == ACCESS_ALLOWED_OBJECT_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_OBJECT_ACE_TYPE ||
           Ace->AceType == ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE;
}

static BOOL
IsDenyAce(PACE_HEADER Ace)
{
    return Ace->AceType == ACCESS_DENIED_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_OBJECT_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_CALLBACK_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE;
}

static BOOL
IsPlainAce(PACE_HEADER Ace)
{
    return Ace->AceType == ACCESS_ALLOWED_ACE_TYPE || Ace->AceType == ACCESS_DENIED_ACE_TYPE;
}

static PSID
GetAceSid(PACE_HEADER Ace)
{
    PACCESS_ALLOWED_OBJECT_ACE ObjectAce = (PACCESS_ALLOWED_OBJECT_ACE)Ace;

    if (IsObjectAce(Ace))
    {
        return (PBYTE)&ObjectAce->ObjectType +
               ((ObjectAce->Flags & ACE_OBJECT_TYPE_PRESENT) ? sizeof(GUID) : 0) +
               ((ObjectAce->Flags & ACE_INHERITED_OBJECT_TYPE_PRESENT) ? sizeof(GUID) : 0);
    }
    if (IsPlainAce(Ace) ||
        Ace->AceType == ACCESS_ALLOWED_CALLBACK_ACE_TYPE ||
        Ace->AceType == ACCESS_DENIED_CALLBACK_ACE_TYPE ||
        Ace->AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE)
        return &((PACCESS_ALLOWED_ACE)Ace)->SidStart;
    return NULL;
}

static VOID
PrintSidName(PSID Sid)
{
    WCHAR Account[256], Domain[256];
    DWORD AccountLength = _countof(Account), DomainLength = _countof(Domain);
    SID_NAME_USE Use;
    PWSTR Text;

    if (LookupAccountSidW(NULL, Sid, Account, &AccountLength, Domain, &DomainLength, &Use))
    {
        if (Domain[0])
        {
            ConPuts(StdOut, Domain);
            ConPuts(StdOut, L"\\");
        }
        ConPuts(StdOut, Account);
    }
    else if (ConvertSidToStringSidW(Sid, &Text))
    {
        ConPuts(StdOut, Text);
        LocalFree(Text);
    }
}

static VOID
PrintRights(ACCESS_MASK Mask, const RIGHT *Rights, ULONG Count)
{
    ACCESS_MASK Shown = 0;
    ULONG i;

    ConPuts(StdOut, L"(");
    for (i = 0; i < Count; i++)
    {
        if ((Mask & Rights[i].Mask) != Rights[i].Mask || !(Rights[i].Mask & ~Shown))
            continue;
        if (Shown)
            ConPuts(StdOut, L",");
        ConPuts(StdOut, Rights[i].Name);
        Shown |= Rights[i].Mask;
    }
    ConPuts(StdOut, L")\n");
}

static VOID
PrintAce(PACE_HEADER Ace)
{
    static const RIGHT LabelRights[] =
    {
        { L"NW", SYSTEM_MANDATORY_LABEL_NO_WRITE_UP },
        { L"NR", SYSTEM_MANDATORY_LABEL_NO_READ_UP },
        { L"NX", SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP },
    };
    ACCESS_MASK Mask = ((PACCESS_ALLOWED_ACE)Ace)->Mask;
    ULONG i;

    if (Ace->AceFlags & INHERITED_ACE)
        ConPuts(StdOut, L"(I)");
    for (i = 0; i < _countof(InheritFlags); i++)
    {
        if (Ace->AceFlags & InheritFlags[i].Flag)
            ConPuts(StdOut, InheritFlags[i].Name);
    }
    if (Ace->AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE)
    {
        PrintRights(Mask, LabelRights, _countof(LabelRights));
        return;
    }

    MapRights(&Mask);
    if (IsDenyAce(Ace))
    {
        if ((Mask & FILE_ALL_ACCESS) == FILE_ALL_ACCESS)
        {
            ConPuts(StdOut, L"(N)\n");
            return;
        }
        ConPuts(StdOut, L"(DENY)");
    }
    PrintRights(Mask, ShownRights, _countof(ShownRights));
}

static ULONG
PrintAcl(PACL Acl, SIZE_T Indent, ULONG Printed)
{
    PACE_HEADER Ace;
    PSID Sid;
    DWORD i;

    for (i = 0; Acl && i < Acl->AceCount; i++)
    {
        if (!GetAce(Acl, i, (PVOID*)&Ace) || !(Sid = GetAceSid(Ace)))
            continue;
        if (Printed++)
            ConPrintf(StdOut, L"%*s", (int)Indent, L"");
        PrintSidName(Sid);
        ConPuts(StdOut, L":");
        PrintAce(Ace);
    }
    return Printed;
}

static VOID
DisplaySecurity(PCWSTR Path, PACL Dacl, PACL Label)
{
    SIZE_T Indent = wcslen(Path) + 1;
    ULONG Printed;

    ConPuts(StdOut, Path);
    ConPuts(StdOut, L" ");
    if (!Dacl)
    {
        ConResPuts(StdOut, IDS_NULL_DACL);
        return;
    }
    Printed = PrintAcl(Dacl, Indent, 0);
    PrintAcl(Label, Indent, Printed);
    ConPuts(StdOut, L"\n");
}

static DWORD
OpenPath(PCWSTR Path, ACCESS_MASK Access, PHANDLE File)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING NtPath;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(Path, &NtPath, NULL, NULL))
        return ERROR_PATH_NOT_FOUND;
    InitializeObjectAttributes(&ObjectAttributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(File, Access | FILE_READ_ATTRIBUTES, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN_FOR_BACKUP_INTENT | (NoFollow ? FILE_OPEN_REPARSE_POINT : 0));
    if (Status == STATUS_ACCESS_DENIED)
    {
        Status = NtOpenFile(File, Access, &ObjectAttributes, &IoStatus,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_OPEN_FOR_BACKUP_INTENT | (NoFollow ? FILE_OPEN_REPARSE_POINT : 0));
    }
    RtlFreeUnicodeString(&NtPath);
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static DWORD
SetFileDacl(HANDLE File, PACL Dacl, BOOL Protected)
{
    return SetSecurityInfo(File, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION |
                           (Protected ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION),
                           NULL, NULL, Dacl, NULL);
}

static BOOL
IsCanonical(PACL Dacl)
{
    PACE_HEADER Ace;
    ULONG Rank, Last = 0;
    DWORD i;

    for (i = 0; i < Dacl->AceCount; i++)
    {
        if (!GetAce(Dacl, i, (PVOID*)&Ace))
            return FALSE;
        if (Ace->AceFlags & INHERITED_ACE)
            Rank = 2;
        else
            Rank = IsDenyAce(Ace) ? 0 : 1;
        if (Rank < Last)
            return FALSE;
        Last = Rank;
    }
    return TRUE;
}

static BOOL
HasSid(PACL Dacl, PSID Sid)
{
    PACE_HEADER Ace;
    PSID AceSid;
    DWORD i;

    for (i = 0; Dacl && i < Dacl->AceCount; i++)
    {
        if (!GetAce(Dacl, i, (PVOID*)&Ace))
            continue;
        AceSid = GetAceSid(Ace);
        if (AceSid && EqualSid(AceSid, Sid))
            return TRUE;
    }
    return FALSE;
}

static PACE_ENTRY
CopyAce(PACE_HEADER Ace)
{
    PACE_ENTRY Item = Allocate(sizeof(*Item));

    Item->Ace = Allocate(Ace->AceSize);
    CopyMemory(Item->Ace, Ace, Ace->AceSize);
    Item->Ace->AceFlags &= ~INHERITED_ACE;
    return Item;
}

static PACE_ENTRY
CreateAce(BYTE Type, BYTE Flags, ACCESS_MASK Mask, PSID Sid)
{
    PACE_ENTRY Item = Allocate(sizeof(*Item));
    DWORD SidLength = GetLengthSid(Sid);
    WORD Size = (WORD)(FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + SidLength);
    PACCESS_ALLOWED_ACE Ace = Allocate(Size);

    assert(!(Flags & INHERITED_ACE));
    Ace->Header.AceType = Type;
    Ace->Header.AceFlags = Flags;
    Ace->Header.AceSize = Size;
    Ace->Mask = Mask;
    CopySid(SidLength, &Ace->SidStart, Sid);
    Item->Ace = &Ace->Header;
    return Item;
}

static VOID
RemoveAce(PACE_ENTRY Item)
{
    list_remove(&Item->Entry);
    Release(Item->Ace);
    Release(Item);
}

static VOID
FreeAces(struct list *Aces)
{
    PACE_ENTRY Item, Next;

    LIST_FOR_EACH_ENTRY_SAFE(Item, Next, Aces, ACE_ENTRY, Entry)
        RemoveAce(Item);
    assert(list_empty(Aces));
}

static BOOL
HasSameAce(struct list *Aces, PACE_ENTRY New)
{
    PACE_ENTRY Item;

    LIST_FOR_EACH_ENTRY(Item, Aces, ACE_ENTRY, Entry)
    {
        if (Item->Ace->AceSize == New->Ace->AceSize && !memcmp(Item->Ace, New->Ace, New->Ace->AceSize))
            return TRUE;
    }
    return FALSE;
}

static ULONG
GetAceRank(PACE_HEADER Ace)
{
    return (IsDenyAce(Ace) ? 0 : CLASS_FLAGS + 1) + (Ace->AceFlags & CLASS_FLAGS);
}

static VOID
InsertAce(struct list *Aces, PACE_ENTRY New)
{
    PACE_ENTRY Item;

    LIST_FOR_EACH_ENTRY(Item, Aces, ACE_ENTRY, Entry)
    {
        if (GetAceRank(Item->Ace) >= GetAceRank(New->Ace))
        {
            list_add_before(&Item->Entry, &New->Entry);
            return;
        }
    }
    list_add_tail(Aces, &New->Entry);
}

static VOID
ApplyRights(struct list *Aces, PEDIT Edit)
{
    BYTE Type = Edit->Kind == EditDeny ? ACCESS_DENIED_ACE_TYPE : ACCESS_ALLOWED_ACE_TYPE;
    ACCESS_MASK Mask = Edit->Mask & ~(MAXIMUM_ALLOWED | ACCESS_SYSTEM_SECURITY), Cleared;
    PACCESS_ALLOWED_ACE Ace;
    PACE_ENTRY Item, Next;
    BOOL Merged = FALSE;

    if (!(Edit->Flags & CLASS_FLAGS))
        MapRights(&Mask);
    Cleared = Mask;
    MapRights(&Cleared);
    Cleared &= ~SYNCHRONIZE;

    LIST_FOR_EACH_ENTRY_SAFE(Item, Next, Aces, ACE_ENTRY, Entry)
    {
        Ace = (PACCESS_ALLOWED_ACE)Item->Ace;
        if (!IsPlainAce(Item->Ace) ||
            (Ace->Header.AceFlags & EXPLICIT_FLAGS) != Edit->Flags ||
            !EqualSid(&Ace->SidStart, Edit->Sid))
            continue;
        if (Ace->Header.AceType != Type)
        {
            MapRights(&Ace->Mask);
            if (Ace->Mask & Cleared)
                Ace->Mask &= ~Cleared;
            if (Ace->Mask == SYNCHRONIZE)
                Ace->Mask = 0;
        }
        else if (Edit->Kind != EditDeny)
        {
            if (Edit->Kind == EditGrantReplace)
                Ace->Mask = Merged ? 0 : Mask;
            else if (!Merged)
                Ace->Mask |= Mask;
            Merged = TRUE;
        }
        if (!Ace->Mask)
            RemoveAce(Item);
    }
    if (!Merged && Mask)
        InsertAce(Aces, CreateAce(Type, Edit->Flags, Mask, Edit->Sid));
}

static VOID
ApplyRemove(struct list *Aces, PEDIT Edit)
{
    PACE_ENTRY Item, Next;
    PSID Sid;

    LIST_FOR_EACH_ENTRY_SAFE(Item, Next, Aces, ACE_ENTRY, Entry)
    {
        if (Edit->Kind != EditRemove && IsDenyAce(Item->Ace) != (Edit->Kind == EditRemoveDeny))
            continue;
        Sid = GetAceSid(Item->Ace);
        if (Sid && EqualSid(Sid, Edit->Sid))
            RemoveAce(Item);
    }
}

static DWORD
BuildDacl(struct list *Aces, PACL *Dacl)
{
    SIZE_T Size = sizeof(ACL);
    BYTE Revision = ACL_REVISION;
    PACE_ENTRY Item;

    LIST_FOR_EACH_ENTRY(Item, Aces, ACE_ENTRY, Entry)
    {
        Size += Item->Ace->AceSize;
        if (IsObjectAce(Item->Ace))
            Revision = ACL_REVISION_DS;
    }
    if (Size > MAXWORD)
        return ERROR_INVALID_ACL;

    *Dacl = Allocate(Size);
    if (!InitializeAcl(*Dacl, (DWORD)Size, Revision))
        return GetLastError();
    LIST_FOR_EACH_ENTRY(Item, Aces, ACE_ENTRY, Entry)
    {
        if (!AddAce(*Dacl, Revision, MAXDWORD, Item->Ace, Item->Ace->AceSize))
            return GetLastError();
    }
    assert((*Dacl)->AceCount == list_count(Aces));
    return ERROR_SUCCESS;
}

static DWORD
EditDacl(HANDLE File, PACL Dacl, BOOL Protected, BOOL Directory)
{
    struct list Aces = LIST_INIT(Aces);
    PACL NewDacl = NULL;
    PACE_HEADER Ace;
    PACE_ENTRY Item;
    PEDIT Edit;
    DWORD Error, i;

    for (i = 0; Dacl && i < Dacl->AceCount; i++)
    {
        if (!GetAce(Dacl, i, (PVOID*)&Ace))
            continue;
        if (Ace->AceFlags & INHERITED_ACE)
            continue;
        Item = CopyAce(Ace);
        list_add_tail(&Aces, &Item->Entry);
    }
    if (Inheritance)
        Protected = Inheritance != L'e';

    LIST_FOR_EACH_ENTRY(Edit, &Edits, EDIT, Entry)
    {
        if (!IsRightsEdit(Edit->Kind))
            ApplyRemove(&Aces, Edit);
        else if (Directory || !Edit->Flags)
            ApplyRights(&Aces, Edit);
    }

    for (i = 0; Dacl && Inheritance == L'd' && i < Dacl->AceCount; i++)
    {
        if (!GetAce(Dacl, i, (PVOID*)&Ace) || !(Ace->AceFlags & INHERITED_ACE))
            continue;
        Item = CopyAce(Ace);
        if (HasSameAce(&Aces, Item))
        {
            Release(Item->Ace);
            Release(Item);
            continue;
        }
        list_add_tail(&Aces, &Item->Entry);
    }

    Error = BuildDacl(&Aces, &NewDacl);
    if (Error == ERROR_SUCCESS)
        Error = SetFileDacl(File, NewDacl, Protected);
    FreeAces(&Aces);
    Release(NewDacl);
    return Error;
}

static DWORD
SetLevel(HANDLE File)
{
    DWORD Buffer[(sizeof(ACL) + sizeof(SYSTEM_MANDATORY_LABEL_ACE) + SECURITY_MAX_SID_SIZE) / sizeof(DWORD)];
    PACL Label = (PACL)Buffer;

    if (!InitializeAcl(Label, sizeof(Buffer), ACL_REVISION) ||
        !AddMandatoryAce(Label, ACL_REVISION, LevelFlags, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, LevelSid))
        return GetLastError();
    return SetSecurityInfo(File, SE_FILE_OBJECT, LABEL_SECURITY_INFORMATION, NULL, NULL, NULL, Label);
}

static DWORD
ModifySecurity(HANDLE File, PACL Dacl, BOOL Protected, BOOL Directory)
{
    DWORD Error = ERROR_SUCCESS;

    if (Inheritance || !list_empty(&Edits))
        Error = EditDacl(File, Dacl, Protected, Directory);
    if (Error == ERROR_SUCCESS && LevelSid && (Directory || !LevelFlags))
        Error = SetLevel(File);
    return Error;
}

static DWORD
SaveLine(PCWSTR Text)
{
    DWORD Size = (DWORD)(wcslen(Text) * sizeof(WCHAR)), Written;

    if (!WriteFile(SaveFile, Text, Size, &Written, NULL) ||
        !WriteFile(SaveFile, L"\r\n", 2 * sizeof(WCHAR), &Written, NULL))
        return GetLastError();
    return ERROR_SUCCESS;
}

static DWORD
SaveSecurity(PCWSTR Name, PSECURITY_DESCRIPTOR Descriptor)
{
    PWSTR Text;
    DWORD Error;

    if (!ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1,
                                                              DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
                                                              &Text, NULL))
        return GetLastError();
    Error = SaveLine(Name);
    if (Error == ERROR_SUCCESS)
        Error = SaveLine(Text);
    LocalFree(Text);
    return Error;
}

static ACCESS_MASK
GetNeededAccess(VOID)
{
    ACCESS_MASK Access = READ_CONTROL;

    if (Verb == VerbSetOwner)
        return WRITE_OWNER;
    if (Verb == VerbReset || Inheritance || !list_empty(&Edits))
        Access |= WRITE_DAC;
    if (LevelSid)
        Access |= WRITE_OWNER;
    return Access;
}

static VOID
ProcessPath(PCWSTR Path, SIZE_T BaseLength)
{
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    FILE_STANDARD_INFO Standard;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PACL Dacl = NULL, Label = NULL;
    DWORD Error, Revision;
    BOOL Counted = TRUE;
    HANDLE File;
    ACL Empty;

    assert(BaseLength <= wcslen(Path));
    Error = OpenPath(Path, GetNeededAccess(), &File);
    if (Error != ERROR_SUCCESS)
    {
        CountFile(Path, Error);
        return;
    }
    if (!GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)))
        Error = GetLastError();
    if (Error == ERROR_SUCCESS && Verb != VerbSetOwner)
    {
        Error = GetSecurityInfo(File, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
                                NULL, NULL, &Dacl, &Label, &Descriptor);
        if (Error == ERROR_SUCCESS && !GetSecurityDescriptorControl(Descriptor, &Control, &Revision))
            Error = GetLastError();
    }

    if (Error == ERROR_SUCCESS)
    {
        switch (Verb)
        {
            case VerbDisplay:
                DisplaySecurity(Path, Dacl, Label);
                break;

            case VerbFindSid:
                if (HasSid(Dacl, VerbSid))
                {
                    SidFound = TRUE;
                    ConResPrintf(StdOut, IDS_SID_FOUND, Path);
                }
                break;

            case VerbVerify:
                Counted = !Quiet;
                if (Dacl && IsCanonical(Dacl))
                {
                    PrintProcessed(Path);
                    break;
                }
                Counted = FALSE;
                ConPuts(StdOut, Path);
                ConResPuts(StdOut, Dacl ? IDS_NOT_CANONICAL : IDS_BAD_LENGTH);
                break;

            case VerbSave:
                Counted = !Quiet;
                Error = SaveSecurity(Path + BaseLength, Descriptor);
                break;

            case VerbReset:
                Error = InitializeAcl(&Empty, sizeof(Empty), ACL_REVISION) ?
                        SetFileDacl(File, &Empty, FALSE) : GetLastError();
                break;

            case VerbSetOwner:
                Error = SetSecurityInfo(File, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, VerbSid, NULL, NULL, NULL);
                break;

            case VerbModify:
                Error = ModifySecurity(File, Dacl, !!(Control & SE_DACL_PROTECTED), Standard.Directory);
                break;

            default:
                assert(FALSE);
                break;
        }
        if (Error == ERROR_SUCCESS && Verb != VerbDisplay && Verb != VerbFindSid && Verb != VerbVerify)
            PrintProcessed(Path);
    }
    if (Counted || Error != ERROR_SUCCESS)
        CountFile(Path, Error);
    if (Descriptor)
        LocalFree(Descriptor);
    CloseHandle(File);
}

static BOOL
CanRecurse(const WIN32_FIND_DATAW *Data)
{
    if (!(Data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return FALSE;
    return !(Data->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !IsReparseTagNameSurrogate(Data->dwReserved0);
}

static VOID
AddDirectory(struct list *Directories, PCWSTR Path, BOOL Matched)
{
    SIZE_T Length = wcslen(Path) + 1;
    PSUBDIRECTORY Item;

    LIST_FOR_EACH_ENTRY(Item, Directories, SUBDIRECTORY, Entry)
    {
        if (!wcscmp(Item->Path, Path))
            return;
    }
    Item = Allocate(FIELD_OFFSET(SUBDIRECTORY, Path) + Length * sizeof(WCHAR));
    Item->Matched = Matched;
    CopyMemory(Item->Path, Path, Length * sizeof(WCHAR));
    list_add_tail(Directories, &Item->Entry);
}

static DWORD
WalkDirectory(PCWSTR Directory, SIZE_T DirectoryLength, PCWSTR Pattern, SIZE_T BaseLength)
{
    struct list Directories = LIST_INIT(Directories);
    BOOL Everything = !wcscmp(Pattern, L"*");
    BOOL Descend = Everything || !wcspbrk(Pattern, L"*?");
    ULONG Pass, Passes = Recurse && !Everything ? 2 : 1;
    PSUBDIRECTORY Item, Next;
    WIN32_FIND_DATAW Data;
    DWORD Error, Handled = 0;
    PWSTR Search, Path;
    HANDLE Find;

    for (Pass = 0; Pass < Passes && !Stopped; Pass++)
    {
        Search = JoinPath(Directory, DirectoryLength, Pass ? L"*" : Pattern);
        Find = FindFirstFileW(Search, &Data);
        if (Find == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            if (Error != ERROR_FILE_NOT_FOUND)
            {
                CountFile(Search, Error);
                Handled++;
                Pass = Passes;
            }
            Release(Search);
            continue;
        }

        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            Path = JoinPath(Directory, DirectoryLength, Data.cFileName);
            if (!Pass)
            {
                ProcessPath(Path, BaseLength);
                Handled++;
            }
            if (Recurse && (Pass || Descend) && CanRecurse(&Data))
                AddDirectory(&Directories, Path, !Pass);
            Release(Path);
        } while (!Stopped && FindNextFileW(Find, &Data));
        Error = Stopped ? ERROR_NO_MORE_FILES : GetLastError();
        FindClose(Find);
        if (Error != ERROR_NO_MORE_FILES)
        {
            CountFile(Search, Error);
            Handled++;
        }
        Release(Search);
    }

    LIST_FOR_EACH_ENTRY_SAFE(Item, Next, &Directories, SUBDIRECTORY, Entry)
    {
        if (!Stopped)
            Handled += WalkDirectory(Item->Path, wcslen(Item->Path), Item->Matched ? L"*" : Pattern, BaseLength);
        list_remove(&Item->Entry);
        Release(Item);
    }
    return Handled;
}

static VOID
ProcessPattern(PCWSTR Pattern)
{
    SIZE_T BaseLength = GetDirectoryLength(Pattern);
    DWORD Attributes, Error;

    if (!wcspbrk(Pattern + BaseLength, L"*?"))
    {
        Attributes = GetFileAttributesW(Pattern);
        Error = Attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
        if (Error == ERROR_SUCCESS && (!Recurse || (Attributes & FILE_ATTRIBUTE_DIRECTORY)))
        {
            ProcessPath(Pattern, BaseLength);
            if (Recurse && !Stopped && !(NoFollow && (Attributes & FILE_ATTRIBUTE_REPARSE_POINT)))
                WalkDirectory(Pattern, wcslen(Pattern), L"*", BaseLength);
            return;
        }
        if (Error != ERROR_SUCCESS && (!Recurse || Error != ERROR_FILE_NOT_FOUND))
        {
            CountFile(Pattern, Error);
            return;
        }
    }
    if (!WalkDirectory(Pattern, BaseLength, Pattern + BaseLength, BaseLength))
        CountFile(Pattern, ERROR_FILE_NOT_FOUND);
}

static DWORD
EnablePrivilege(PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges;
    DWORD Error = ERROR_SUCCESS;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return GetLastError();
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) ||
        !AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) ||
        GetLastError() == ERROR_NOT_ALL_ASSIGNED)
        Error = GetLastError();
    CloseHandle(Token);
    return Error;
}

static PSID
SubstituteSid(PSID Sid)
{
    PSUBSTITUTE Substitute;

    LIST_FOR_EACH_ENTRY(Substitute, &Substitutes, SUBSTITUTE, Entry)
    {
        if (EqualSid(Sid, Substitute->OldSid))
            return Substitute->NewSid;
    }
    return Sid;
}

static DWORD
RestoreDacl(HANDLE File, PACL Dacl, BOOL Protected)
{
    struct list Aces = LIST_INIT(Aces);
    PACL NewDacl = NULL;
    PACCESS_ALLOWED_ACE Allowed;
    PACE_ENTRY Item;
    PACE_HEADER Ace;
    DWORD Error, i;

    if (!Dacl)
        return SetFileDacl(File, NULL, Protected);
    for (i = 0; i < Dacl->AceCount; i++)
    {
        if (!GetAce(Dacl, i, (PVOID*)&Ace) || (Ace->AceFlags & INHERITED_ACE))
            continue;
        Allowed = (PACCESS_ALLOWED_ACE)Ace;
        Item = IsPlainAce(Ace) ?
               CreateAce(Ace->AceType, Ace->AceFlags, Allowed->Mask, SubstituteSid(&Allowed->SidStart)) :
               CopyAce(Ace);
        list_add_tail(&Aces, &Item->Entry);
    }
    Error = BuildDacl(&Aces, &NewDacl);
    if (Error == ERROR_SUCCESS)
        Error = SetFileDacl(File, NewDacl, Protected);
    FreeAces(&Aces);
    Release(NewDacl);
    return Error;
}

static DWORD
RestoreSecurity(PCWSTR Path, PCWSTR Text)
{
    SECURITY_DESCRIPTOR_CONTROL Control;
    PSECURITY_DESCRIPTOR Descriptor;
    PACL Dacl, Label;
    BOOL DaclPresent, LabelPresent, Defaulted;
    DWORD Error = ERROR_SUCCESS, Revision;
    HANDLE File;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL))
        return GetLastError();
    if (!GetSecurityDescriptorControl(Descriptor, &Control, &Revision) ||
        !GetSecurityDescriptorDacl(Descriptor, &DaclPresent, &Dacl, &Defaulted) ||
        !GetSecurityDescriptorSacl(Descriptor, &LabelPresent, &Label, &Defaulted))
    {
        Error = GetLastError();
        LocalFree(Descriptor);
        return Error;
    }
    LabelPresent = LabelPresent && Label;

    Error = OpenPath(Path, READ_CONTROL | WRITE_DAC | (LabelPresent ? WRITE_OWNER : 0), &File);
    if (Error != ERROR_SUCCESS)
    {
        LocalFree(Descriptor);
        return Error;
    }
    if (DaclPresent)
        Error = RestoreDacl(File, Dacl, !!(Control & SE_DACL_PROTECTED));
    if (Error == ERROR_SUCCESS && LabelPresent)
        Error = SetSecurityInfo(File, SE_FILE_OBJECT, LABEL_SECURITY_INFORMATION, NULL, NULL, NULL, Label);
    CloseHandle(File);
    LocalFree(Descriptor);
    return Error;
}

static PWSTR
NextLine(PWSTR *Position)
{
    PWSTR Line = *Position, End = Line + wcscspn(Line, L"\r\n");

    if (!*Line)
        return NULL;
    if (End[0] == L'\r' && End[1] == L'\n')
        *End++ = UNICODE_NULL;
    if (*End)
        *End++ = UNICODE_NULL;
    *Position = End;
    return Line;
}

static DWORD
ReadSaved(PWSTR *Text)
{
    LARGE_INTEGER Size;
    DWORD Error = ERROR_SUCCESS, Read;
    HANDLE File;

    File = CreateFileW(VerbArgument, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!GetFileSizeEx(File, &Size))
        Error = GetLastError();
    else if (Size.QuadPart >= MAXLONG)
        Error = ERROR_FILE_TOO_LARGE;
    if (Error == ERROR_SUCCESS)
    {
        *Text = Allocate((SIZE_T)Size.QuadPart + 2 * sizeof(WCHAR));
        if (!ReadFile(File, *Text, Size.LowPart, &Read, NULL))
        {
            Error = GetLastError();
            Release(*Text);
        }
    }
    CloseHandle(File);
    return Error;
}

static VOID
RestoreFiles(PCWSTR Directory)
{
    PWSTR Text, Position, Name, Security, Path;
    DWORD Error;

    Error = EnablePrivilege(L"SeRestorePrivilege");
    if (Error != ERROR_SUCCESS)
    {
        PrintSystemError(NULL, Error);
        StopOnError(Error);
        return;
    }
    Error = ReadSaved(&Text);
    if (Error != ERROR_SUCCESS)
    {
        ConPuts(StdErr, _wcserror(Error == ERROR_ACCESS_DENIED ? EACCES : ENOENT));
        ConPuts(StdErr, L"\n");
        ExitCode = ERROR_FILE_NOT_FOUND;
        return;
    }

    Position = Text;
    while (!Stopped && (Name = NextLine(&Position)) != NULL && (Security = NextLine(&Position)) != NULL)
    {
        Path = JoinPath(Directory, wcslen(Directory), Name);
        Error = RestoreSecurity(Path, Security);
        if (Error == ERROR_SUCCESS)
            PrintProcessed(Path);
        CountFile(Path, Error);
        Release(Path);
    }
    Release(Text);
}

static DWORD
FindSids(VOID)
{
    PSUBSTITUTE Substitute;
    PEDIT Edit;
    DWORD Error;

    LIST_FOR_EACH_ENTRY(Edit, &Edits, EDIT, Entry)
    {
        Edit->Sid = FindSid(Edit->Name);
        if (Edit->Sid)
            continue;
        Error = GetLastError();
        if (IsRightsEdit(Edit->Kind))
        {
            Failed++;
            PrintSystemError(Edit->Name, Error);
        }
        return Error;
    }
    LIST_FOR_EACH_ENTRY(Substitute, &Substitutes, SUBSTITUTE, Entry)
    {
        Substitute->OldSid = FindSid(Substitute->OldName);
        if (Substitute->OldSid)
            Substitute->NewSid = FindSid(Substitute->NewName);
        if (!Substitute->NewSid)
        {
            Error = GetLastError();
            PrintSystemError(NULL, Error);
            return Error;
        }
    }
    if (Verb == VerbSetOwner || Verb == VerbFindSid)
    {
        VerbSid = FindSid(VerbArgument);
        if (!VerbSid)
        {
            Error = GetLastError();
            if (Verb == VerbFindSid)
                ConResPuts(StdOut, IDS_SID_NOT_FOUND);
            else
                PrintSystemError(NULL, Error);
            return Error;
        }
    }
    return ERROR_SUCCESS;
}

static BOOL
FindLevel(PCWSTR LevelName)
{
    static const struct
    {
        PCWSTR Name;
        WELL_KNOWN_SID_TYPE Type;
    } Levels[] =
    {
        { L"Low", WinLowLabelSid },
        { L"Medium", WinMediumLabelSid },
        { L"High", WinHighLabelSid },
    };
    DWORD Size = SECURITY_MAX_SID_SIZE;
    SIZE_T Length;
    PCWSTR Name;
    ULONG i;

    LevelFlags = 0;
    Name = ParseInheritFlags(LevelName, &LevelFlags);
    Length = wcslen(Name);
    for (i = 0; Length && i < _countof(Levels); i++)
    {
        if (_wcsnicmp(Name, Levels[i].Name, Length))
            continue;
        if (!LevelSid)
            LevelSid = Allocate(Size);
        return CreateWellKnownSid(Levels[i].Type, NULL, LevelSid, &Size);
    }
    return FALSE;
}

static VOID
Run(PCWSTR Name)
{
    int i;

    ExitCode = FindSids();
    if (ExitCode != ERROR_SUCCESS)
        return;
    for (i = 0; i < LevelCount; i++)
    {
        if (FindLevel(LevelNames[i]))
            continue;
        Failed++;
        PrintSystemError(LevelNames[i], ERROR_INVALID_PARAMETER);
        ExitCode = ERROR_INVALID_PARAMETER;
        return;
    }

    switch (Verb)
    {
        case VerbRestore:
            RestoreFiles(Name);
            break;

        case VerbSave:
            SaveFile = CreateFileW(VerbArgument, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (SaveFile == INVALID_HANDLE_VALUE)
            {
                ConPuts(StdErr, _wcserror(GetLastError() == ERROR_ACCESS_DENIED ? EACCES : ENOENT));
                ConPuts(StdErr, L"\n");
                ExitCode = ERROR_INVALID_PARAMETER;
                return;
            }
            ProcessPattern(Name);
            CloseHandle(SaveFile);
            break;

        case VerbSetOwner:
            EnablePrivilege(L"SeTakeOwnershipPrivilege");
            EnablePrivilege(L"SeRestorePrivilege");
            ProcessPattern(Name);
            break;

        default:
            ProcessPattern(Name);
            break;
    }
    if (Verb == VerbFindSid && !SidFound)
        ConResPuts(StdOut, IDS_SID_NOT_FOUND);
}

static BOOL
SelectVerb(VERB New)
{
    if (Verb != VerbDisplay && (Verb != VerbModify || New != VerbModify))
        return FALSE;
    Verb = New;
    return TRUE;
}

static BOOL
ParseSwitch(PCWSTR Option)
{
    static const struct
    {
        PCWSTR Name;
        PBOOL Value;
    } Switches[] =
    {
        { L"/T", &Recurse },
        { L"/C", &KeepGoing },
        { L"/L", &NoFollow },
        { L"/Q", &Quiet },
    };
    ULONG i;

    for (i = 0; i < _countof(Switches); i++)
    {
        if (!_wcsicmp(Option, Switches[i].Name))
        {
            *Switches[i].Value = TRUE;
            return TRUE;
        }
    }
    return FALSE;
}

static int
ParseArguments(int argc, WCHAR **argv)
{
    static const struct
    {
        PCWSTR Name;
        EDIT_KIND Kind;
    } EditOptions[] =
    {
        { L"/grant", EditGrant },
        { L"/grant:r", EditGrantReplace },
        { L"/deny", EditDeny },
        { L"/remove", EditRemove },
        { L"/remove:g", EditRemoveGrant },
        { L"/remove:d", EditRemoveDeny },
    };
    static const struct
    {
        PCWSTR Name;
        VERB Verb;
        BOOL HasArgument;
    } VerbOptions[] =
    {
        { L"/verify", VerbVerify, FALSE },
        { L"/reset", VerbReset, FALSE },
        { L"/save", VerbSave, TRUE },
        { L"/restore", VerbRestore, TRUE },
        { L"/findsid", VerbFindSid, TRUE },
        { L"/setowner", VerbSetOwner, TRUE },
    };
    PSUBSTITUTE Substitute;
    PCWSTR Option;
    int Arg, First;
    ULONG i;

    for (Arg = 2; Arg < argc; Arg++)
    {
        Option = argv[Arg];
        if (ParseSwitch(Option))
            continue;

        for (i = 0; i < _countof(EditOptions); i++)
        {
            if (!_wcsicmp(Option, EditOptions[i].Name))
                break;
        }
        if (i < _countof(EditOptions))
        {
            if (!SelectVerb(VerbModify))
                return InvalidParameter(Option);
            First = Arg + 1;
            while (Arg + 1 < argc && argv[Arg + 1][0] != L'/')
            {
                Arg++;
                if (!AddEdit(EditOptions[i].Kind, argv[Arg]))
                    return InvalidParameter(argv[Arg]);
            }
            if (Arg < First)
                return InvalidParameter(Option);
            continue;
        }

        for (i = 0; i < _countof(VerbOptions); i++)
        {
            if (!_wcsicmp(Option, VerbOptions[i].Name))
                break;
        }
        if (i < _countof(VerbOptions))
        {
            if (!SelectVerb(VerbOptions[i].Verb))
                return InvalidParameter(Option);
            if (VerbOptions[i].HasArgument)
            {
                if (Arg + 1 >= argc)
                    return InvalidParameter(Option);
                VerbArgument = argv[++Arg];
            }
            continue;
        }

        if (!_wcsicmp(Option, L"/inheritance:e") || !_wcsicmp(Option, L"/inheritance:d") ||
            !_wcsicmp(Option, L"/inheritance:r"))
        {
            if (!SelectVerb(VerbModify))
                return InvalidParameter(Option);
            if (!Inheritance || towlower(Option[13]) != L'e')
                Inheritance = towlower(Option[13]);
            continue;
        }
        if (!_wcsicmp(Option, L"/setintegritylevel") && Arg + 1 < argc && argv[Arg + 1][0] != L'/')
        {
            if (!SelectVerb(VerbModify))
                return InvalidParameter(Option);
            LevelNames = &argv[Arg + 1];
            LevelCount = 0;
            while (Arg + 1 < argc && argv[Arg + 1][0] != L'/')
            {
                Arg++;
                LevelCount++;
            }
            continue;
        }
        if (!_wcsicmp(Option, L"/substitute") && Arg + 2 < argc)
        {
            Substitute = Allocate(sizeof(*Substitute));
            Substitute->OldName = argv[++Arg];
            Substitute->NewName = argv[++Arg];
            list_add_tail(&Substitutes, &Substitute->Entry);
            continue;
        }
        return InvalidParameter(Option);
    }
    if (!list_empty(&Substitutes) && Verb != VerbRestore)
        return InvalidParameter(L"/substitute");
    return ERROR_SUCCESS;
}

int
wmain(int argc, WCHAR **argv)
{
    int Error;

    ConInitStdStreams();

    if (argc < 2)
    {
        PrintUsage();
        return ERROR_BAD_ARGUMENTS;
    }
    if (argv[1][0] == L'/')
    {
        PrintUsage();
        if (!wcscmp(argv[1], L"/?"))
            return ERROR_SUCCESS;
        ConResPuts(StdErr, IDS_FIRST_PARAMETER);
        return ERROR_INVALID_PARAMETER;
    }

    Error = ParseArguments(argc, argv);
    if (Error != ERROR_SUCCESS)
        return Error;
    Run(argv[1]);
    ConResPrintf(StdOut, IDS_SUMMARY, Succeeded, Failed);
    return (int)ExitCode;
}
