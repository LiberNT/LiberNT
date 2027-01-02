/*
 * PE file resources
 *
 * Based on Wine-11.14 (dlls/ntdll/resource.c)
 *
 * Copyright 1995 Thomas Sandford
 * Copyright 1996 Martin von Loewis
 * Copyright 2003 Alexandre Julliard
 * Copyright 1993 Robert J. Amstadt
 * Copyright 1995 Alexandre Julliard
 * Copyright 1997 Marcus Meissner
 * Copyright 2026 LiberNT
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

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_RESOURCE_TAG_MASK ((ULONG_PTR)3)
#define RTLP_RESOURCE_TAG_FILE ((ULONG_PTR)1)

#define RTLP_FIND_FLAG(Bit) (1UL << (Bit))
#define RTLP_FIND_DATA_ONLY RTLP_FIND_FLAG(1)
#define RTLP_FIND_NEUTRAL RTLP_FIND_FLAG(5)
#define RTLP_FIND_REFUSED (RTLP_FIND_FLAG(10) | RTLP_FIND_FLAG(11))
#define RTLP_FIND_OTHER_MODULE (RTLP_FIND_FLAG(0) | RTLP_FIND_FLAG(6))
#define RTLP_FIND_UNKNOWN (~(RTLP_FIND_FLAG(20) - 1))

#define RTLP_LANGUAGE_NAME_LENGTH 85
#define RTLP_NO_RESOURCE_LANGUAGE MAXULONG

typedef struct _RTLP_RESOURCE_VIEW
{
    PUCHAR Base;
    ULONG_PTR End;
    PUCHAR Root;
} RTLP_RESOURCE_VIEW, *PRTLP_RESOURCE_VIEW;

static
LONG
RtlpResourceFault(
    _In_ NTSTATUS Code)
{
    if (Code == STATUS_ACCESS_VIOLATION ||
        Code == STATUS_IN_PAGE_ERROR ||
        Code == STATUS_DATATYPE_MISALIGNMENT)
    {
        return EXCEPTION_EXECUTE_HANDLER;
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

static
NTSTATUS
RtlpOpenResources(
    _In_ PVOID BaseAddress,
    _Out_ PRTLP_RESOURCE_VIEW View)
{
    PIMAGE_NT_HEADERS NtHeaders;
    ULONG Size;

    View->Root = RtlImageDirectoryEntryToData(BaseAddress, TRUE, IMAGE_DIRECTORY_ENTRY_RESOURCE, &Size);
    if (View->Root == NULL)
        return STATUS_RESOURCE_DATA_NOT_FOUND;

    View->Base = (PUCHAR)((ULONG_PTR)BaseAddress & ~RTLP_RESOURCE_TAG_MASK);
    NtHeaders = RtlImageNtHeader(View->Base);
    if (NtHeaders == NULL)
        return STATUS_RESOURCE_DATA_NOT_FOUND;

    View->End = (ULONG_PTR)View->Base + NtHeaders->OptionalHeader.SizeOfImage;
    if (View->End < (ULONG_PTR)View->Base)
        return STATUS_INVALID_IMAGE_FORMAT;

    ASSERT(((ULONG_PTR)View->Base & RTLP_RESOURCE_TAG_MASK) == 0);
    return STATUS_SUCCESS;
}

static
PVOID
RtlpResourcePointer(
    _In_ const RTLP_RESOURCE_VIEW *View,
    _In_ ULONG Offset)
{
    ULONG_PTR Address = (ULONG_PTR)View->Root + Offset;

    if (Address < (ULONG_PTR)View->Root || Address > View->End)
        return NULL;

    return (PVOID)Address;
}

static
NTSTATUS
RtlpFindResourceById(
    _In_ const RTLP_RESOURCE_VIEW *View,
    _In_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _In_ USHORT Id,
    _Out_ PIMAGE_RESOURCE_DIRECTORY_ENTRY *Found)
{
    PIMAGE_RESOURCE_DIRECTORY_ENTRY Entries = (PIMAGE_RESOURCE_DIRECTORY_ENTRY)(Directory + 1);
    LONG Low = Directory->NumberOfNamedEntries;
    LONG High = Low + Directory->NumberOfIdEntries - 1;
    LONG Middle;

    *Found = NULL;
    if ((ULONG_PTR)&Entries[High + 1] > View->End)
        return STATUS_INVALID_IMAGE_FORMAT;

    while (Low <= High)
    {
        Middle = (Low + High) / 2;
        if (Entries[Middle].Id == Id)
        {
            *Found = &Entries[Middle];
            break;
        }

        if (Entries[Middle].Id > Id)
            High = Middle - 1;
        else
            Low = Middle + 1;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpFindResourceByName(
    _In_ const RTLP_RESOURCE_VIEW *View,
    _In_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _In_ ULONG_PTR Name,
    _Out_ PIMAGE_RESOURCE_DIRECTORY_ENTRY *Found)
{
    PIMAGE_RESOURCE_DIRECTORY_ENTRY Entries = (PIMAGE_RESOURCE_DIRECTORY_ENTRY)(Directory + 1);
    PIMAGE_RESOURCE_DIR_STRING_U String;
    LONG Low = 0, High = Directory->NumberOfNamedEntries - 1;
    LONG Middle;
    SIZE_T Length;
    int Order;

    if (IS_INTRESOURCE(Name))
        return RtlpFindResourceById(View, Directory, (USHORT)Name, Found);

    *Found = NULL;
    if ((ULONG_PTR)&Entries[Directory->NumberOfNamedEntries + Directory->NumberOfIdEntries] > View->End)
        return STATUS_INVALID_IMAGE_FORMAT;

    Length = wcslen((PCWSTR)Name);
    while (Low <= High)
    {
        Middle = (Low + High) / 2;
        String = RtlpResourcePointer(View, Entries[Middle].NameOffset);
        if (String == NULL)
            return STATUS_INVALID_IMAGE_FORMAT;

        Order = wcsncmp((PCWSTR)Name, String->NameString, String->Length);
        if (Order == 0 && Length == String->Length)
        {
            *Found = &Entries[Middle];
            break;
        }

        if (Order < 0)
            High = Middle - 1;
        else
            Low = Middle + 1;
    }

    return STATUS_SUCCESS;
}

ULONG
RtlpAddResourceLanguage(
    _Inout_updates_(RTLP_MAX_RESOURCE_LANGUAGES) PUSHORT Languages,
    _In_ ULONG Count,
    _In_ USHORT Language)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Languages[Index] == Language)
            return Count;
    }

    ASSERT(Count < RTLP_MAX_RESOURCE_LANGUAGES);
    Languages[Count] = Language;
    return Count + 1;
}

static
NTSTATUS
RtlpFindResourceLanguage(
    _In_ const RTLP_RESOURCE_VIEW *View,
    _In_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _In_ USHORT Language,
    _Out_ PIMAGE_RESOURCE_DIRECTORY_ENTRY *Found)
{
    USHORT Languages[RTLP_MAX_RESOURCE_LANGUAGES];
    ULONG Count = 0, Index;
    NTSTATUS Status;

    Count = RtlpAddResourceLanguage(Languages, Count, Language);
    Count = RtlpAddResourceLanguage(Languages, Count, MAKELANGID(PRIMARYLANGID(Language), SUBLANG_NEUTRAL));
    Count = RtlpAddResourceLanguage(Languages, Count, MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL));
    if (PRIMARYLANGID(Language) == LANG_NEUTRAL)
        Count = RtlpAddDefaultResourceLanguages(Languages, Count, Language);

    for (Index = 0; Index < Count; Index++)
    {
        Status = RtlpFindResourceById(View, Directory, Languages[Index], Found);
        if (!NT_SUCCESS(Status) || *Found != NULL)
            return Status;
    }

    if (PRIMARYLANGID(Language) == LANG_NEUTRAL &&
        Directory->NumberOfNamedEntries + Directory->NumberOfIdEntries != 0)
    {
        *Found = (PIMAGE_RESOURCE_DIRECTORY_ENTRY)(Directory + 1);
    }

    return STATUS_SUCCESS;
}

/* Data that stands where a directory is expected ends the search for data. */
NTSTATUS
LdrpFindModuleResourceEntry(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO Info,
    _In_ ULONG Level,
    _Out_ PVOID *Resource,
    _In_ BOOLEAN WantDirectory,
    _Out_opt_ PULONG Language)
{
    static const NTSTATUS Missing[] =
    {
        STATUS_RESOURCE_TYPE_NOT_FOUND,
        STATUS_RESOURCE_NAME_NOT_FOUND,
        STATUS_RESOURCE_LANG_NOT_FOUND,
    };
    PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry;
    PIMAGE_RESOURCE_DIRECTORY Directory;
    RTLP_RESOURCE_VIEW View;
    NTSTATUS Status;
    PVOID Target;
    ULONG Depth;

    ASSERT(Level <= RTL_NUMBER_OF(Missing));
    ASSERT(Level != 0 || WantDirectory);

    Status = RtlpOpenResources(BaseAddress, &View);
    if (!NT_SUCCESS(Status))
        return Status;

    Directory = (PIMAGE_RESOURCE_DIRECTORY)View.Root;
    for (Depth = 0; Depth < Level; Depth++)
    {
        if (Depth == 0)
            Status = RtlpFindResourceByName(&View, Directory, Info->Type, &Entry);
        else if (Depth == 1)
            Status = RtlpFindResourceByName(&View, Directory, Info->Name, &Entry);
        else
            Status = RtlpFindResourceLanguage(&View, Directory, (USHORT)Info->Language, &Entry);

        if (!NT_SUCCESS(Status))
            return Status;
        if (Entry == NULL || (WantDirectory && !Entry->DataIsDirectory))
            return Missing[Depth];

        Target = RtlpResourcePointer(&View, Entry->OffsetToDirectory);
        if (Target == NULL)
            return STATUS_INVALID_IMAGE_FORMAT;

        if (!Entry->DataIsDirectory)
        {
            if (Language != NULL)
                *Language = (Depth == 2) ? Entry->Id : RTLP_NO_RESOURCE_LANGUAGE;
            *Resource = Target;
            return STATUS_SUCCESS;
        }

        Directory = Target;
    }

    if (!WantDirectory)
        return STATUS_INVALID_PARAMETER;

    *Resource = Directory;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrFindResource_U(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO ResourceInfo,
    _In_ ULONG Level,
    _Out_ PIMAGE_RESOURCE_DATA_ENTRY *ResourceDataEntry)
{
    NTSTATUS Status;
    PVOID Resource;

    if (Level != RESOURCE_DATA_LEVEL)
        return STATUS_INVALID_PARAMETER_3;

    _SEH2_TRY
    {
        Status = RtlpFindResourceEntry(BaseAddress, ResourceInfo, Level, &Resource, FALSE, NULL);
        if (NT_SUCCESS(Status))
            *ResourceDataEntry = Resource;
    }
    _SEH2_EXCEPT(RtlpResourceFault(_SEH2_GetExceptionCode()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
LdrFindResourceDirectory_U(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO ResourceInfo,
    _In_ ULONG Level,
    _Out_ PIMAGE_RESOURCE_DIRECTORY *ResourceDirectory)
{
    NTSTATUS Status;
    PVOID Resource;

    if (Level > RESOURCE_DATA_LEVEL)
        return STATUS_INVALID_PARAMETER_3;

    _SEH2_TRY
    {
        Status = RtlpFindResourceEntry(BaseAddress, ResourceInfo, Level, &Resource, TRUE, NULL);
        if (NT_SUCCESS(Status))
            *ResourceDirectory = Resource;
    }
    _SEH2_EXCEPT(RtlpResourceFault(_SEH2_GetExceptionCode()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
RtlpLocateResourceData(
    _In_ PVOID BaseAddress,
    _In_ PIMAGE_RESOURCE_DATA_ENTRY Entry,
    _Out_opt_ PVOID *Resource,
    _Out_opt_ PULONG Size)
{
    RTLP_RESOURCE_VIEW View;
    PIMAGE_NT_HEADERS NtHeaders;
    ULONG_PTR Data;
    ULONG Offset, Length;
    NTSTATUS Status;

    BaseAddress = RtlpGetResourceModuleForEntry(BaseAddress, Entry);
    Status = RtlpOpenResources(BaseAddress, &View);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((ULONG_PTR)Entry < (ULONG_PTR)View.Base ||
        (ULONG_PTR)Entry > View.End ||
        View.End - (ULONG_PTR)Entry < sizeof(*Entry))
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    Offset = Entry->OffsetToData;
    Length = Entry->Size;
    Data = (ULONG_PTR)View.Base + Offset;

    if ((ULONG_PTR)BaseAddress & RTLP_RESOURCE_TAG_FILE)
    {
        NtHeaders = RtlImageNtHeader(View.Base);
        if (NtHeaders == NULL)
            return STATUS_RESOURCE_DATA_NOT_FOUND;

        if (Offset >= NtHeaders->OptionalHeader.SizeOfHeaders)
            Data = (ULONG_PTR)RtlImageRvaToVa(NtHeaders, View.Base, Offset, NULL);
        if (Data == 0)
            return STATUS_RESOURCE_DATA_NOT_FOUND;
    }

    if (Resource != NULL)
    {
        if (Data < (ULONG_PTR)View.Base || Data > View.End || View.End - Data < Length)
            return STATUS_INVALID_IMAGE_FORMAT;

        *Resource = (PVOID)Data;
    }

    if (Size != NULL)
        *Size = Length;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrAccessResource(
    _In_ PVOID BaseAddress,
    _In_ PIMAGE_RESOURCE_DATA_ENTRY ResourceDataEntry,
    _Out_opt_ PVOID *Resource,
    _Out_opt_ PULONG Size)
{
    NTSTATUS Status;

    if (BaseAddress == NULL || ResourceDataEntry == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        Status = RtlpLocateResourceData(BaseAddress, ResourceDataEntry, Resource, Size);
    }
    _SEH2_EXCEPT(RtlpResourceFault(_SEH2_GetExceptionCode()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
ULONG_PTR
RtlpResourceEntryName(
    _In_ PUCHAR Root,
    _In_ PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry)
{
    if (Entry->NameIsString)
        return (ULONG_PTR)(Root + Entry->NameOffset);

    return Entry->Id;
}

static
BOOLEAN
RtlpResourceEntryMatches(
    _In_ PUCHAR Root,
    _In_ PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry,
    _In_ ULONG_PTR Name)
{
    PIMAGE_RESOURCE_DIR_STRING_U String;

    if (IS_INTRESOURCE(Name))
        return !Entry->NameIsString && Entry->Id == (USHORT)Name;
    if (!Entry->NameIsString)
        return FALSE;

    String = (PIMAGE_RESOURCE_DIR_STRING_U)(Root + Entry->NameOffset);
    return wcslen((PCWSTR)Name) == String->Length &&
           wcsncmp((PCWSTR)Name, String->NameString, String->Length) == 0;
}

typedef struct _RTLP_RESOURCE_ENUM
{
    PVOID BaseAddress;
    PUCHAR Root;
    PLDR_RESOURCE_INFO Info;
    ULONG Level;
    PLDR_ENUM_RESOURCE_INFO Resources;
    ULONG Room;
    ULONG Count;
} RTLP_RESOURCE_ENUM, *PRTLP_RESOURCE_ENUM;

static
VOID
RtlpReportResource(
    _Inout_ PRTLP_RESOURCE_ENUM Enum,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _In_ PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry)
{
    PIMAGE_RESOURCE_DATA_ENTRY Data = (PIMAGE_RESOURCE_DATA_ENTRY)(Enum->Root + Entry->OffsetToData);
    PLDR_ENUM_RESOURCE_INFO Resource;
    ULONG Offset = Data->OffsetToData;
    ULONG Size = Data->Size;

    if (Enum->Resources != NULL && Enum->Count < Enum->Room)
    {
        Resource = &Enum->Resources[Enum->Count];
        Resource->Type = Type;
        Resource->Name = Name;
        Resource->Language = Entry->Id;
        Resource->Data = (PUCHAR)Enum->BaseAddress + Offset;
        Resource->Size = Size;
        Resource->Reserved = 0;
    }

    Enum->Count++;
}

static
NTSTATUS
RtlpEnumResourceLevel(
    _Inout_ PRTLP_RESOURCE_ENUM Enum,
    _In_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _In_ ULONG Depth,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name)
{
    PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry = (PIMAGE_RESOURCE_DIRECTORY_ENTRY)(Directory + 1);
    ULONG Remaining = Directory->NumberOfNamedEntries + Directory->NumberOfIdEntries;
    PIMAGE_RESOURCE_DIRECTORY Child;
    ULONG_PTR EntryName;
    NTSTATUS Status;

    ASSERT(Depth < RESOURCE_DATA_LEVEL);

    for (; Remaining != 0; Remaining--, Entry++)
    {
        if (Depth < Enum->Level)
        {
            if (Depth == 0 && !RtlpResourceEntryMatches(Enum->Root, Entry, Enum->Info->Type))
                continue;
            if (Depth == 1 && !RtlpResourceEntryMatches(Enum->Root, Entry, Enum->Info->Name))
                continue;
            if (Depth == 2 && Entry->Name != Enum->Info->Language)
                continue;
        }

        if (!Entry->DataIsDirectory != (Depth == RESOURCE_DATA_LEVEL - 1))
            return STATUS_INVALID_IMAGE_FORMAT;

        if (Depth == RESOURCE_DATA_LEVEL - 1)
        {
            RtlpReportResource(Enum, Type, Name, Entry);
            continue;
        }

        EntryName = RtlpResourceEntryName(Enum->Root, Entry);
        Child = (PIMAGE_RESOURCE_DIRECTORY)(Enum->Root + Entry->OffsetToDirectory);
        if (Depth == 0)
            Status = RtlpEnumResourceLevel(Enum, Child, 1, EntryName, 0);
        else
            Status = RtlpEnumResourceLevel(Enum, Child, 2, Type, EntryName);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrEnumResources(
    _In_ PVOID ImageBase,
    _In_ PLDR_RESOURCE_INFO ResourceInfo,
    _In_ ULONG Level,
    _Inout_ ULONG *ResourceCount,
    _Out_writes_to_(*ResourceCount, *ResourceCount) LDR_ENUM_RESOURCE_INFO *Resources)
{
    RTLP_RESOURCE_ENUM Enum;
    NTSTATUS Status;
    ULONG Size;

    Enum.BaseAddress = ImageBase;
    Enum.Info = ResourceInfo;
    Enum.Level = Level;
    Enum.Resources = Resources;
    Enum.Room = *ResourceCount;
    Enum.Count = 0;
    *ResourceCount = 0;

    Enum.Root = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_RESOURCE, &Size);
    if (Enum.Root == NULL)
        return STATUS_RESOURCE_DATA_NOT_FOUND;

    Status = RtlpEnumResourceLevel(&Enum, (PIMAGE_RESOURCE_DIRECTORY)Enum.Root, 0, 0, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    *ResourceCount = Enum.Count;
    if (Enum.Count != 0 && (Resources == NULL || Enum.Count > Enum.Room))
        return STATUS_INFO_LENGTH_MISMATCH;

    return STATUS_SUCCESS;
}

/* TODO: the flags that choose between the module and its language file have no effect */
static
NTSTATUS
RtlpCheckFindFlags(
    _In_ ULONG Flags,
    _In_ ULONG Refused,
    _In_ BOOLEAN WantSize)
{
    if (Flags & (RTLP_FIND_REFUSED | Refused))
        return STATUS_INVALID_PARAMETER;
    if (Flags & RTLP_FIND_UNKNOWN)
        return STATUS_INVALID_PARAMETER_4;
    if (Flags & RTLP_FIND_OTHER_MODULE)
        return STATUS_INVALID_PARAMETER_3;
    if ((Flags & RTLP_FIND_FLAG(15)) ||
        (Flags & (RTLP_FIND_FLAG(3) | RTLP_FIND_FLAG(4))) == (RTLP_FIND_FLAG(3) | RTLP_FIND_FLAG(4)) ||
        (Flags & (RTLP_FIND_FLAG(8) | RTLP_FIND_FLAG(9))) == (RTLP_FIND_FLAG(8) | RTLP_FIND_FLAG(9)) ||
        (Flags & (RTLP_FIND_FLAG(12) | RTLP_FIND_FLAG(13))) == (RTLP_FIND_FLAG(12) | RTLP_FIND_FLAG(13)))
    {
        return STATUS_INVALID_PARAMETER_4;
    }
    if (Flags & RTLP_FIND_FLAG(17))
        return STATUS_INVALID_PARAMETER;
    if (Flags & RTLP_FIND_FLAG(19))
        return WantSize ? STATUS_INVALID_IMAGE_FORMAT : STATUS_INVALID_PARAMETER;

    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpReturnLanguageName(
    _In_ USHORT Language,
    _Out_writes_opt_(*Length) PWSTR Buffer,
    _Inout_opt_ PULONG Length)
{
    WCHAR Text[RTLP_LANGUAGE_NAME_LENGTH + 1];
    UNICODE_STRING Name;
    ULONG Needed, Room;

    if (Length == NULL)
        return STATUS_SUCCESS;

    RtlInitEmptyUnicodeString(&Name, Text, sizeof(Text) - sizeof(WCHAR));
    if (Language != 0 && !RtlLCIDToCultureName(Language, &Name))
        return STATUS_INVALID_PARAMETER;

    ASSERT(Name.Length < sizeof(Text));
    Text[Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
    Needed = Name.Length / sizeof(WCHAR) + 1;

    Room = *Length;
    *Length = Needed;
    if (Buffer == NULL || Room < Needed)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(Buffer, Text, Needed * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpReadResourceLanguage(
    _In_ ULONG_PTR Language,
    _Out_ PUSHORT LanguageId)
{
    WCHAR Text[RTLP_LANGUAGE_NAME_LENGTH + 1];
    UNICODE_STRING Name;
    LCID Locale;

    *LanguageId = 0;
    if (IS_INTRESOURCE(Language))
    {
        if (Language == 0)
            return STATUS_SUCCESS;

        RtlInitEmptyUnicodeString(&Name, Text, sizeof(Text));
        if (PRIMARYLANGID(Language) == LANG_NEUTRAL ||
            PRIMARYLANGID(Language) == LANG_INVARIANT ||
            !RtlLCIDToCultureName((LCID)Language, &Name))
        {
            return STATUS_INVALID_PARAMETER;
        }

        *LanguageId = (USHORT)Language;
        return STATUS_SUCCESS;
    }

    if (*(PCWSTR)Language == UNICODE_NULL)
        return STATUS_SUCCESS;

    RtlInitUnicodeString(&Name, (PCWSTR)Language);
    if (!RtlCultureNameToLCID(&Name, &Locale))
        return STATUS_INVALID_PARAMETER;

    *LanguageId = LANGIDFROMLCID(Locale);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrResFindResource(
    _In_ PVOID BaseAddress,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _In_ ULONG_PTR Language,
    _Out_opt_ PVOID *Resource,
    _Out_opt_ PSIZE_T Size,
    _Out_writes_opt_(*FoundLanguageLength) PWSTR FoundLanguage,
    _Inout_opt_ PULONG FoundLanguageLength,
    _In_ ULONG Flags)
{
    USHORT LanguageId;
    ULONG FoundId = RTLP_NO_RESOURCE_LANGUAGE;
    LDR_RESOURCE_INFO Info;
    NTSTATUS Status;
    PVOID Entry, Data;
    ULONG Length;

    Status = RtlpCheckFindFlags(Flags, RTLP_FIND_DATA_ONLY, (BOOLEAN)(Size != NULL));
    if (!NT_SUCCESS(Status))
        return Status;
    if (BaseAddress == NULL || (FoundLanguage != NULL && FoundLanguageLength == NULL))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        Status = RtlpReadResourceLanguage(Language, &LanguageId);
        if (!NT_SUCCESS(Status))
            _SEH2_LEAVE;

        Info.Type = Type;
        Info.Name = Name;
        Info.Language = (Flags & RTLP_FIND_NEUTRAL) ? MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL) : LanguageId;

        Status = RtlpFindResourceEntry(BaseAddress, &Info, RESOURCE_DATA_LEVEL, &Entry, FALSE, &FoundId);
        if (Status == STATUS_INVALID_PARAMETER || (NT_SUCCESS(Status) && FoundId == RTLP_NO_RESOURCE_LANGUAGE))
            Status = STATUS_INVALID_IMAGE_FORMAT;
        if (NT_SUCCESS(Status))
            Status = LdrAccessResource(BaseAddress, Entry, &Data, &Length);
        if (!NT_SUCCESS(Status))
            _SEH2_LEAVE;

        if (Resource != NULL)
            *Resource = Data;
        if (Size != NULL)
            *Size = Length;

        Status = RtlpReturnLanguageName((USHORT)FoundId, FoundLanguage, FoundLanguageLength);
    }
    _SEH2_EXCEPT(RtlpResourceFault(_SEH2_GetExceptionCode()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
LdrResFindResourceDirectory(
    _In_ PVOID BaseAddress,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _Out_opt_ PIMAGE_RESOURCE_DIRECTORY *Directory,
    _Out_writes_opt_(*FoundLanguageLength) PWSTR FoundLanguage,
    _Inout_opt_ PULONG FoundLanguageLength,
    _In_ ULONG Flags)
{
    LDR_RESOURCE_INFO Info;
    NTSTATUS Status;
    PVOID Found;
    ULONG Level;

    Status = RtlpCheckFindFlags(Flags, 0, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    if (BaseAddress == NULL ||
        (Type == 0 && Name == 0) ||
        (FoundLanguage != NULL && FoundLanguageLength == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Info.Type = Type;
    Info.Name = Name;
    Info.Language = 0;
    Level = (Name != 0) ? 2 : 1;

    _SEH2_TRY
    {
        Status = RtlpFindResourceEntry(BaseAddress, &Info, Level, &Found, TRUE, NULL);
        if ((Status == STATUS_RESOURCE_TYPE_NOT_FOUND || Status == STATUS_RESOURCE_NAME_NOT_FOUND) &&
            NT_SUCCESS(RtlpFindResourceEntry(BaseAddress, &Info, Level, &Found, FALSE, NULL)))
        {
            Status = STATUS_INVALID_IMAGE_FORMAT;
        }
        if (!NT_SUCCESS(Status))
            _SEH2_LEAVE;

        if (Directory != NULL)
            *Directory = Found;

        Status = RtlpReturnLanguageName(0, FoundLanguage, FoundLanguageLength);
    }
    _SEH2_EXCEPT(RtlpResourceFault(_SEH2_GetExceptionCode()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}
