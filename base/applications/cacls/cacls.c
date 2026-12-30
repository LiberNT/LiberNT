/*
 * ReactOS Control ACLs Program
 * Copyright (C) 2006 Thomas Weidenmueller
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "precomp.h"

#define CACLS_READ        (FILE_GENERIC_READ | FILE_GENERIC_EXECUTE)
#define CACLS_WRITE       (FILE_GENERIC_WRITE | FILE_EXECUTE)
#define CACLS_CHANGE      (CACLS_READ | FILE_GENERIC_WRITE | DELETE)
#define CACLS_CHANGE_ANY  (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | DELETE)
#define CACLS_BAD_USE     8023

typedef enum _VERB
{
    VerbDeny,
    VerbReplace,
    VerbGrant,
    VerbRevoke,
    VerbCount
} VERB;

typedef struct _USER_ENTRY
{
    PSID Sid;
    ACCESS_MASK Mask;
    VERB Verb;
    BOOL Deny;
} USER_ENTRY, *PUSER_ENTRY;

typedef struct _VERB_ARGUMENTS
{
    PWSTR *Users;
    DWORD Count;
} VERB_ARGUMENTS, *PVERB_ARGUMENTS;

static BOOL OptionT, OptionM, OptionL, OptionS, OptionE, OptionC;
static PCWSTR NewSddl;
static VERB_ARGUMENTS Verbs[VerbCount];
static PUSER_ENTRY Entries;
static DWORD EntryCount;
static BOOL Editing;
static DWORD Processed;

static const struct
{
    DWORD Access;
    UINT Id;
} AccessRights[] =
{
    { STANDARD_RIGHTS_ALL, IDS_STANDARD_RIGHTS_ALL },
    { DELETE, IDS_DELETE },
    { READ_CONTROL, IDS_READ_CONTROL },
    { WRITE_DAC, IDS_WRITE_DAC },
    { WRITE_OWNER, IDS_WRITE_OWNER },
    { SYNCHRONIZE, IDS_SYNCHRONIZE },
    { STANDARD_RIGHTS_REQUIRED, IDS_STANDARD_RIGHTS_REQUIRED },
    { SPECIFIC_RIGHTS_ALL, IDS_SPECIFIC_RIGHTS_ALL },
    { ACCESS_SYSTEM_SECURITY, IDS_ACCESS_SYSTEM_SECURITY },
    { MAXIMUM_ALLOWED, IDS_MAXIMUM_ALLOWED },
    { GENERIC_READ, IDS_GENERIC_READ },
    { GENERIC_WRITE, IDS_GENERIC_WRITE },
    { GENERIC_EXECUTE, IDS_GENERIC_EXECUTE },
    { GENERIC_ALL, IDS_GENERIC_ALL },
    { FILE_GENERIC_READ, IDS_FILE_GENERIC_READ },
    { FILE_GENERIC_WRITE, IDS_FILE_GENERIC_WRITE },
    { FILE_GENERIC_EXECUTE, IDS_FILE_GENERIC_EXECUTE },
    { FILE_READ_DATA, IDS_FILE_READ_DATA },
    { FILE_WRITE_DATA, IDS_FILE_WRITE_DATA },
    { FILE_APPEND_DATA, IDS_FILE_APPEND_DATA },
    { FILE_READ_EA, IDS_FILE_READ_EA },
    { FILE_WRITE_EA, IDS_FILE_WRITE_EA },
    { FILE_EXECUTE, IDS_FILE_EXECUTE },
    { FILE_DELETE_CHILD, IDS_FILE_DELETE_CHILD },
    { FILE_READ_ATTRIBUTES, IDS_FILE_READ_ATTRIBUTES },
    { FILE_WRITE_ATTRIBUTES, IDS_FILE_WRITE_ATTRIBUTES },
};

static PVOID Allocate(SIZE_T Size)
{
    PVOID Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);

    if (!Data)
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return Data;
}

static VOID Free(PVOID Data)
{
    if (Data)
        HeapFree(GetProcessHeap(), 0, Data);
}

static DWORD PrintError(DWORD Error)
{
    if (Error == ERROR_BAD_ARGUMENTS || Error == CACLS_BAD_USE)
        ConResPuts(StdOut, IDS_HELP);
    if (Error == CACLS_BAD_USE)
        ConResPuts(StdOut, IDS_INVALID_ARGUMENTS);
    else if (Error != ERROR_BAD_ARGUMENTS)
        ConMsgPuts(StdOut, FORMAT_MESSAGE_FROM_SYSTEM, NULL, Error, LANG_USER_DEFAULT);
    return Error;
}

static PWSTR JoinPath(PCWSTR Folder, PCWSTR Name)
{
    SIZE_T Length = wcslen(Folder), Size = Length + wcslen(Name) + 2;
    PWSTR Path = Allocate(Size * sizeof(WCHAR));

    if (!Path)
        return NULL;
    StringCchCopyW(Path, Size, Folder);
    if (Length && Folder[Length - 1] != L'\\')
        StringCchCatW(Path, Size, L"\\");
    StringCchCatW(Path, Size, Name);
    return Path;
}

static DWORD ParseArguments(int Count, WCHAR *Arguments[])
{
    static const WCHAR Letters[VerbCount] = { L'D', L'P', L'G', L'R' };
    int i, Verb;

    if (Count < 2 || Arguments[1][0] == L'/')
        return ERROR_BAD_ARGUMENTS;
    for (i = 2; i < Count; i++)
    {
        PCWSTR Argument = Arguments[i];
        BOOL *Option = NULL;
        WCHAR Letter;

        if (Argument[0] != L'/' || !Argument[1])
            return ERROR_BAD_ARGUMENTS;
        Letter = towupper(Argument[1]);
        if (Letter == L'S' && Argument[2] == L':')
        {
            if (OptionS || !Argument[3])
                return ERROR_BAD_ARGUMENTS;
            NewSddl = Argument + 3;
            OptionS = TRUE;
            continue;
        }
        if (Argument[2])
            return ERROR_BAD_ARGUMENTS;
        for (Verb = 0; Verb < VerbCount && Letters[Verb] != Letter; Verb++);
        if (Verb < VerbCount)
        {
            if (Verbs[Verb].Count)
                return ERROR_BAD_ARGUMENTS;
            Verbs[Verb].Users = &Arguments[i + 1];
            while (i + 1 < Count && Arguments[i + 1][0] != L'/')
            {
                Verbs[Verb].Count++;
                i++;
            }
            if (!Verbs[Verb].Count)
                return ERROR_BAD_ARGUMENTS;
            continue;
        }
        switch (Letter)
        {
            case L'T': Option = &OptionT; break;
            case L'M': Option = &OptionM; break;
            case L'L': Option = &OptionL; break;
            case L'S': Option = &OptionS; break;
            case L'E': Option = &OptionE; break;
            case L'C': Option = &OptionC; break;
        }
        if (!Option || *Option)
            return ERROR_BAD_ARGUMENTS;
        *Option = TRUE;
    }
    for (Verb = 0, Count = 0; Verb < VerbCount; Verb++)
        Count += Verbs[Verb].Count != 0;
    if ((Verbs[VerbRevoke].Count && !OptionE) || (NewSddl && (OptionE || Count)))
        return ERROR_BAD_ARGUMENTS;
    if ((OptionE && Count > 1) || (OptionS && Count))
        return CACLS_BAD_USE;
    Editing = OptionE || NewSddl || Count;
    return ERROR_SUCCESS;
}

static DWORD FindSid(PCWSTR User, PSID *Sid)
{
    DWORD SidSize = 0, DomainSize = 0, Error;
    PWSTR Domain;
    SID_NAME_USE Use;

    LookupAccountNameW(NULL, User, NULL, &SidSize, NULL, &DomainSize, &Use);
    Error = GetLastError();
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return Error;
    *Sid = Allocate(SidSize);
    Domain = Allocate((DomainSize + 1) * sizeof(WCHAR));
    if (!*Sid || !Domain)
        Error = ERROR_NOT_ENOUGH_MEMORY;
    else
        Error = LookupAccountNameW(NULL, User, *Sid, &SidSize, Domain, &DomainSize, &Use) ? ERROR_SUCCESS : GetLastError();
    Free(Domain);
    return Error;
}

static BOOL ParseRights(PWSTR User, PUSER_ENTRY Entry)
{
    PWSTR Colon = wcsrchr(User, L':');

    if (!Colon || !Colon[1] || Colon[2])
        return FALSE;
    switch (towupper(Colon[1]))
    {
        case L'R': Entry->Mask = CACLS_READ; break;
        case L'W': Entry->Mask = CACLS_WRITE; break;
        case L'C': Entry->Mask = CACLS_CHANGE; break;
        case L'F': Entry->Mask = FILE_ALL_ACCESS; break;
        case L'N':
            if (Entry->Verb != VerbReplace)
                return FALSE;
            Entry->Deny = TRUE;
            break;
        default:
            return FALSE;
    }
    *Colon = UNICODE_NULL;
    return TRUE;
}

static DWORD FindUsers(VOID)
{
    DWORD Total = 0, Error, Verb, i, j;

    for (Verb = 0; Verb < VerbCount; Verb++)
        Total += Verbs[Verb].Count;
    if (!Total)
        return ERROR_SUCCESS;
    Entries = Allocate(Total * sizeof(*Entries));
    if (!Entries)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (Verb = 0; Verb < VerbCount; Verb++)
    {
        for (i = 0; i < Verbs[Verb].Count; i++)
        {
            PUSER_ENTRY Entry = &Entries[EntryCount++];

            Entry->Verb = Verb;
            Entry->Deny = Verb == VerbDeny;
            Entry->Mask = FILE_ALL_ACCESS;
            if ((Verb == VerbGrant || Verb == VerbReplace) && !ParseRights(Verbs[Verb].Users[i], Entry))
                return CACLS_BAD_USE;
        }
    }
    for (Verb = 0, Total = 0; Verb < VerbCount; Verb++)
    {
        for (i = 0; i < Verbs[Verb].Count; i++)
        {
            Error = FindSid(Verbs[Verb].Users[i], &Entries[Total++].Sid);
            if (Error != ERROR_SUCCESS)
                return Error;
        }
    }
    for (i = 0; i < EntryCount; i++)
    {
        for (j = 0; j < i; j++)
        {
            if (EqualSid(Entries[i].Sid, Entries[j].Sid))
                return CACLS_BAD_USE;
        }
    }
    return ERROR_SUCCESS;
}

static HANDLE OpenLink(PCWSTR Path, ACCESS_MASK Access)
{
    return CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
}

static BOOL GetItemSecurity(PCWSTR Path, PSECURITY_DESCRIPTOR Descriptor, DWORD Size, DWORD *Needed)
{
    HANDLE Link;
    DWORD Error;

    if (!OptionL)
        return GetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor, Size, Needed);
    Link = OpenLink(Path, READ_CONTROL);
    if (Link == INVALID_HANDLE_VALUE)
        return FALSE;
    Error = GetKernelObjectSecurity(Link, DACL_SECURITY_INFORMATION, Descriptor, Size, Needed) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(Link);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static BOOL SetItemSecurity(PCWSTR Path, PSECURITY_DESCRIPTOR Descriptor)
{
    HANDLE Link;
    DWORD Error;

    if (!OptionL)
        return SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor);
    Link = OpenLink(Path, WRITE_DAC);
    if (Link == INVALID_HANDLE_VALUE)
        return FALSE;
    Error = SetKernelObjectSecurity(Link, DACL_SECURITY_INFORMATION, Descriptor) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(Link);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static DWORD ReadDescriptor(PCWSTR Path, PSECURITY_DESCRIPTOR *Descriptor)
{
    DWORD Size = 0, Error;

    *Descriptor = NULL;
    for (;;)
    {
        Error = GetItemSecurity(Path, *Descriptor, Size, &Size) ? ERROR_SUCCESS : GetLastError();
        if (Error != ERROR_INSUFFICIENT_BUFFER)
            return Error;
        Free(*Descriptor);
        *Descriptor = Allocate(Size);
        if (!*Descriptor)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
}

static BOOL IsDenyAce(PACE_HEADER Ace)
{
    return Ace->AceType == ACCESS_DENIED_ACE_TYPE || Ace->AceType == ACCESS_DENIED_OBJECT_ACE_TYPE ||
           Ace->AceType == ACCESS_DENIED_CALLBACK_ACE_TYPE || Ace->AceType == ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE;
}

static BOOL IsPlainAce(PACE_HEADER Ace)
{
    return Ace->AceType == ACCESS_ALLOWED_ACE_TYPE || Ace->AceType == ACCESS_DENIED_ACE_TYPE;
}

static UINT Spaces(UINT Count)
{
    ConPrintf(StdOut, L"%*s", Count, L"");
    return Count;
}

static UINT PrintAccount(PSID Sid)
{
    WCHAR *Name, *Domain;
    DWORD NameSize = 0, DomainSize = 0;
    SID_NAME_USE Use;
    UINT Length = 0;

    LookupAccountSidW(NULL, Sid, NULL, &NameSize, NULL, &DomainSize, &Use);
    Name = Allocate((NameSize + 1) * sizeof(WCHAR));
    Domain = Allocate((DomainSize + 1) * sizeof(WCHAR));
    if (Name && Domain && LookupAccountSidW(NULL, Sid, Name, &NameSize, Domain, &DomainSize, &Use))
    {
        if (*Domain)
        {
            ConPuts(StdOut, Domain);
            ConPuts(StdOut, L"\\");
            Length += (UINT)wcslen(Domain) + 1;
        }
        ConPuts(StdOut, Name);
        ConPuts(StdOut, L":");
        Length += (UINT)wcslen(Name) + 1;
    }
    else
    {
        Length = ConResPuts(StdOut, IDS_UNKNOWN_ACCOUNT);
    }
    Free(Name);
    Free(Domain);
    return Length;
}

static VOID PrintAce(PACE_HEADER Header, UINT Indent)
{
    static const struct
    {
        BYTE Flag;
        UINT Id;
    } Flags[] =
    {
        { OBJECT_INHERIT_ACE, IDS_ABBR_OI }, { CONTAINER_INHERIT_ACE, IDS_ABBR_CI }, { NO_PROPAGATE_INHERIT_ACE, IDS_ABBR_NP },
        { INHERIT_ONLY_ACE, IDS_ABBR_IO }, { INHERITED_ACE, IDS_ABBR_ID },
    };
    PACCESS_ALLOWED_ACE Ace = (PACCESS_ALLOWED_ACE)Header;
    BOOL Deny = IsDenyAce(Header), Full = Ace->Mask == FILE_ALL_ACCESS || Ace->Mask == GENERIC_ALL;
    UINT i;

    Indent += PrintAccount(&Ace->SidStart);
    for (i = 0; i < _countof(Flags); i++)
    {
        if (Header->AceFlags & Flags[i].Flag)
            Indent += ConResPuts(StdOut, Flags[i].Id);
    }
    if (Full)
    {
        ConResPuts(StdOut, Deny ? IDS_ABBR_NONE : IDS_ABBR_FULL);
    }
    else if (!Deny && Ace->Mask == CACLS_READ)
    {
        ConResPuts(StdOut, IDS_ABBR_READ);
    }
    else if (!Deny && (Ace->Mask == CACLS_CHANGE || Ace->Mask == CACLS_CHANGE_ANY))
    {
        ConResPuts(StdOut, IDS_ABBR_CHANGE);
    }
    else
    {
        if (Deny)
            ConResPuts(StdOut, IDS_DENY);
        ConResPuts(StdOut, IDS_SPECIAL_ACCESS);
        ConPuts(StdOut, L"\n");
        for (i = 0; i < _countof(AccessRights); i++)
        {
            if ((Ace->Mask & AccessRights[i].Access) == AccessRights[i].Access)
            {
                Spaces(Indent);
                ConResPuts(StdOut, AccessRights[i].Id);
                ConPuts(StdOut, L"\n");
            }
        }
    }
    ConPuts(StdOut, L" \n");
}

static DWORD ShowItem(PCWSTR Path)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Present, Defaulted, First = TRUE;
    PACL Dacl = NULL;
    PACE_HEADER Ace;
    UINT Indent = (UINT)wcslen(Path) + 1;
    DWORD Error, i;

    Error = ReadDescriptor(Path, &Descriptor);
    if (Error == ERROR_SUCCESS && !GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted))
        Error = GetLastError();
    if (Error == ERROR_SUCCESS && OptionS)
    {
        PWSTR Sddl;

        if (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl, NULL))
        {
            ConPuts(StdOut, Path);
            ConPuts(StdOut, L" \"");
            ConPuts(StdOut, Sddl);
            ConPuts(StdOut, L"\"\n\n");
            LocalFree(Sddl);
        }
        else
        {
            Error = GetLastError();
        }
    }
    else if (Error == ERROR_SUCCESS)
    {
        ConPuts(StdOut, Path);
        if (!Present || !Dacl)
        {
            ConPuts(StdOut, L" ");
            ConResPuts(StdOut, IDS_NO_ACL);
        }
        else
        {
            for (i = 0; GetAce(Dacl, i, (PVOID *)&Ace); i++)
            {
                if (!IsPlainAce(Ace))
                    continue;
                Spaces(First ? 1 : Indent);
                First = FALSE;
                PrintAce(Ace, Indent);
            }
        }
        ConPuts(StdOut, L"\n");
    }
    Free(Descriptor);
    return Error;
}

static BOOL IsCanonical(PACL Dacl)
{
    PACE_HEADER Ace;
    DWORD i;
    BOOL Allow = FALSE;

    for (i = 0; GetAce(Dacl, i, (PVOID *)&Ace); i++)
    {
        if (Ace->AceFlags & INHERITED_ACE)
            continue;
        if (!IsDenyAce(Ace))
            Allow = TRUE;
        else if (Allow)
            return FALSE;
    }
    return TRUE;
}

static PUSER_ENTRY FindEntry(PACE_HEADER Ace)
{
    DWORD i;

    if (!IsPlainAce(Ace))
        return NULL;
    for (i = 0; i < EntryCount; i++)
    {
        if (EqualSid(&((PACCESS_ALLOWED_ACE)Ace)->SidStart, Entries[i].Sid))
            return &Entries[i];
    }
    return NULL;
}

static BOOL AddEntries(PACL Dacl, BOOL Deny, BYTE Flags, const DWORD *Merged)
{
    DWORD i;

    for (i = 0; i < EntryCount; i++)
    {
        if (Entries[i].Verb == VerbRevoke || Entries[i].Deny != Deny || Merged[i])
            continue;
        if (Deny ? !AddAccessDeniedAceEx(Dacl, ACL_REVISION, Flags, Entries[i].Mask, Entries[i].Sid)
                 : !AddAccessAllowedAceEx(Dacl, ACL_REVISION, Flags, Entries[i].Mask, Entries[i].Sid))
            return FALSE;
    }
    return TRUE;
}

/* Merged receives, for each granted user, the number (from 1) of the entry that takes the new rights */
static DWORD FindMerged(PACL Old, BYTE Flags, DWORD *Merged)
{
    PUSER_ENTRY Entry;
    PACE_HEADER Ace;
    DWORD i;

    for (i = 0; GetAce(Old, i, (PVOID *)&Ace); i++)
    {
        Entry = FindEntry(Ace);
        if (!Entry || Entry->Verb != VerbGrant || IsDenyAce(Ace) || Merged[Entry - Entries])
            continue;
        if (Flags && (Ace->AceFlags & VALID_INHERIT_FLAGS & ~INHERITED_ACE) != Flags)
            return ERROR_INVALID_DATA;
        Merged[Entry - Entries] = i + 1;
    }
    return ERROR_SUCCESS;
}

static BOOL CopyAces(PACL Dacl, PACL Old, BYTE Inherited, const DWORD *Merged)
{
    PUSER_ENTRY Entry;
    PACE_HEADER Ace;
    DWORD Count = 0, i;

    while (GetAce(Dacl, Count, (PVOID *)&Ace))
        Count++;
    for (i = 0; GetAce(Old, i, (PVOID *)&Ace); i++)
    {
        ACCESS_MASK Mask = 0;

        if ((Ace->AceFlags & INHERITED_ACE) != Inherited)
            continue;
        Entry = FindEntry(Ace);
        if (Entry)
        {
            if (Entry->Verb != VerbGrant)
                continue;
            Mask = ((PACCESS_ALLOWED_ACE)Ace)->Mask;
            if (IsDenyAce(Ace))
                Mask &= ~Entry->Mask;
            else if (Merged[Entry - Entries] == i + 1)
                Mask |= Entry->Mask;
            if (!Mask)
                continue;
        }
        if (!AddAce(Dacl, Dacl->AclRevision, MAXDWORD, Ace, Ace->AceSize) || !GetAce(Dacl, Count, (PVOID *)&Ace))
            return FALSE;
        Count++;
        if (Entry)
            ((PACCESS_ALLOWED_ACE)Ace)->Mask = Mask;
    }
    return TRUE;
}

static DWORD BuildDacl(PACL Old, BOOL Folder, PACL *NewDacl)
{
    BYTE Flags = Folder ? OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE : 0;
    DWORD Size = Old ? Old->AclSize : sizeof(ACL), Error = ERROR_SUCCESS, *Merged, i;
    PACL Dacl;

    *NewDacl = NULL;
    if (Old && !IsCanonical(Old))
        return ERROR_INVALID_DATA;
    for (i = 0; i < EntryCount; i++)
        Size += FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(Entries[i].Sid);
    if (Size > MAXWORD)
        return ERROR_ALLOTTED_SPACE_EXCEEDED;
    Dacl = Allocate(Size);
    Merged = Allocate((EntryCount + 1) * sizeof(*Merged));
    if (!Dacl || !Merged)
        Error = ERROR_NOT_ENOUGH_MEMORY;
    if (Error == ERROR_SUCCESS && Old)
        Error = FindMerged(Old, Flags, Merged);
    if (Error == ERROR_SUCCESS &&
        (!InitializeAcl(Dacl, Size, Old ? max(Old->AclRevision, ACL_REVISION) : ACL_REVISION) ||
         !AddEntries(Dacl, TRUE, Flags, Merged) ||
         (Old && !CopyAces(Dacl, Old, 0, Merged)) ||
         !AddEntries(Dacl, FALSE, Flags, Merged) ||
         (Old && !CopyAces(Dacl, Old, INHERITED_ACE, Merged))))
        Error = GetLastError();
    Free(Merged);
    if (Error == ERROR_SUCCESS)
        *NewDacl = Dacl;
    else
        Free(Dacl);
    return Error;
}

static DWORD EditItem(PCWSTR Path, BOOL Folder)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR NewDescriptor;
    PACL Old = NULL, New = NULL;
    BOOL Present, Defaulted;
    DWORD Error = ERROR_SUCCESS;

    if (OptionE)
    {
        Error = ReadDescriptor(Path, &Descriptor);
        if (Error == ERROR_SUCCESS && !GetSecurityDescriptorDacl(Descriptor, &Present, &Old, &Defaulted))
            Error = GetLastError();
    }
    if (Error == ERROR_SUCCESS)
        Error = BuildDacl(Old, Folder, &New);
    if (Error == ERROR_SUCCESS)
    {
        if (!InitializeSecurityDescriptor(&NewDescriptor, SECURITY_DESCRIPTOR_REVISION) ||
            !SetSecurityDescriptorDacl(&NewDescriptor, TRUE, New, FALSE) || !SetItemSecurity(Path, &NewDescriptor))
            Error = GetLastError();
    }
    Free(New);
    Free(Descriptor);
    return Error;
}

static DWORD ReplaceItem(PCWSTR Path)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Present, Defaulted;
    PACL Dacl = NULL;
    DWORD Error;
    HANDLE Link;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(NewSddl, SDDL_REVISION_1, &Descriptor, NULL))
        return ERROR_INVALID_PARAMETER;
    if (!GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted) || !Present)
    {
        LocalFree(Descriptor);
        return ERROR_INVALID_PARAMETER;
    }
    if (OptionL)
    {
        Link = OpenLink(Path, READ_CONTROL | WRITE_DAC);
        if (Link == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
        }
        else
        {
            Error = SetSecurityInfo(Link, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL, NULL,
                                    Dacl, NULL);
            CloseHandle(Link);
        }
    }
    else
    {
        Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      NULL, NULL, Dacl, NULL);
    }
    LocalFree(Descriptor);
    return Error;
}

static DWORD ProcessItem(PCWSTR Path, DWORD Attributes)
{
    BOOL Folder = (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    PWSTR Volume = NULL;
    DWORD Error;

    if (OptionM)
    {
        WCHAR Name[MAX_PATH];

        if (!Folder || !(Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return ERROR_SUCCESS;
        Volume = JoinPath(Path, L"");
        if (!Volume)
            return ERROR_NOT_ENOUGH_MEMORY;
        if (!GetVolumeNameForVolumeMountPointW(Volume, Name, _countof(Name)))
        {
            Free(Volume);
            return ERROR_SUCCESS;
        }
    }
    if (!Editing || (OptionS && !NewSddl && !OptionE))
        Error = ShowItem(Volume ? Volume : Path);
    else
        Error = NewSddl ? ReplaceItem(Volume ? Volume : Path) : EditItem(Volume ? Volume : Path, Folder);
    if (Error == ERROR_SUCCESS)
    {
        Processed++;
        if (Editing)
        {
            ConResPuts(StdOut, Folder ? IDS_PROCESSED_DIR : IDS_PROCESSED_FILE);
            ConPuts(StdOut, Volume ? Volume : Path);
            ConPuts(StdOut, L"\n");
        }
    }
    else if (Error == ERROR_ACCESS_DENIED && OptionC)
    {
        PrintError(Error);
        Processed++;
        Error = ERROR_SUCCESS;
    }
    Free(Volume);
    return Error;
}

static BOOL IsSubfolder(const WIN32_FIND_DATAW *Data)
{
    return (Data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(Data->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

/* A replaced list is stored from the innermost item outwards, everything else from the outermost inwards */
static DWORD Walk(PCWSTR Folder, PCWSTR Pattern, BOOL Items)
{
    PWSTR Search = JoinPath(Folder, Items ? Pattern : L"*"), Path;
    WIN32_FIND_DATAW Data;
    BOOL All = !wcscmp(Pattern, L"*"), Nested = NewSddl && All && OptionT;
    DWORD Error = ERROR_SUCCESS;
    HANDLE Find;

    if (!Search)
        return ERROR_NOT_ENOUGH_MEMORY;
    Find = FindFirstFileW(Search, &Data);
    Free(Search);
    if (Find == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        if (OptionT && (Error == ERROR_FILE_NOT_FOUND || (Error == ERROR_ACCESS_DENIED && OptionC)))
            Error = ERROR_SUCCESS;
    }
    else
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L"..") || (!Items && !IsSubfolder(&Data)))
                continue;
            Path = JoinPath(Folder, Data.cFileName);
            if (!Path)
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            if (Nested && IsSubfolder(&Data))
                Error = Walk(Path, Pattern, TRUE);
            if (Error == ERROR_SUCCESS)
                Error = Items ? ProcessItem(Path, Data.dwFileAttributes) : Walk(Path, Pattern, TRUE);
            Free(Path);
        } while (Error == ERROR_SUCCESS && FindNextFileW(Find, &Data));
        if (Error == ERROR_SUCCESS && GetLastError() != ERROR_NO_MORE_FILES)
            Error = GetLastError();
        FindClose(Find);
    }
    if (Error == ERROR_SUCCESS && Items && OptionT && !Nested)
        Error = Walk(Folder, Pattern, FALSE);
    return Error;
}

static DWORD ProcessArgument(PCWSTR Argument)
{
    DWORD Size = GetFullPathNameW(Argument, 0, NULL, NULL), Error, Attributes;
    PWSTR Path, Name = NULL;

    if (!Size)
        return GetLastError();
    Path = Allocate(Size * sizeof(WCHAR));
    if (!Path)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!GetFullPathNameW(Argument, Size, Path, NULL))
    {
        Error = GetLastError();
        Free(Path);
        return Error;
    }
    Attributes = wcspbrk(Path, L"*?") ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(Path);
    Name = wcsrchr(Path, L'\\');
    if (PathIsRootW(Path))
    {
        if (Attributes == INVALID_FILE_ATTRIBUTES)
        {
            Error = GetLastError();
        }
        else
        {
            Error = NewSddl && OptionT ? Walk(Path, L"*", TRUE) : ERROR_SUCCESS;
            if (Error == ERROR_SUCCESS)
                Error = ProcessItem(Path, Attributes);
            if (Error == ERROR_SUCCESS && !NewSddl && OptionT)
                Error = Walk(Path, L"*", TRUE);
        }
    }
    else if (!Name || !Name[1])
    {
        Error = ERROR_FILE_NOT_FOUND;
    }
    else
    {
        BOOL Tree = OptionT && Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
        PWSTR Folder = Allocate((Name - Path + 2) * sizeof(WCHAR));

        if (!Folder)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
        }
        else
        {
            CopyMemory(Folder, Path, (Name - Path + 1) * sizeof(WCHAR));
            Error = Tree && NewSddl ? Walk(Path, L"*", TRUE) : ERROR_SUCCESS;
            OptionT = OptionT && !Tree;
            if (Error == ERROR_SUCCESS)
                Error = Walk(Folder, Name + 1, TRUE);
            OptionT = OptionT || Tree;
            if (Error == ERROR_SUCCESS && Tree && !NewSddl)
                Error = Walk(Path, L"*", TRUE);
            Free(Folder);
        }
    }
    Free(Path);
    if (Error == ERROR_SUCCESS && !Processed && !Editing && !OptionM)
        Error = ERROR_NO_MORE_FILES;
    return Error;
}

static DWORD AskUser(BOOL *Yes)
{
    WCHAR Line[64];

    ConResPuts(StdOut, IDS_ARE_YOU_SURE);
    if (!fgetws(Line, _countof(Line), stdin))
        return ERROR_INVALID_PARAMETER;
    *Yes = towupper(Line[0]) == L'Y';
    return ERROR_SUCCESS;
}

int wmain(int argc, WCHAR *argv[])
{
    BOOL Yes = TRUE;
    DWORD Error, i;

    ConInitStdStreams();

    Error = ParseArguments(argc, argv);
    if (Error == ERROR_SUCCESS)
        Error = FindUsers();
    if (Error == ERROR_SUCCESS && Editing && !OptionE)
        Error = AskUser(&Yes);
    if (Error == ERROR_SUCCESS && Yes)
        Error = ProcessArgument(argv[1]);
    if (Error != ERROR_SUCCESS)
        PrintError(Error);
    for (i = 0; i < EntryCount; i++)
        Free(Entries[i].Sid);
    Free(Entries);
    return Error;
}
