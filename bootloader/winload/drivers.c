/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Boot start drivers of a control set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "../lib/hive.h"
#include "drivers.h"

#define OSL_KEY_CHARS     256
#define OSL_LAST          0xFFFFFFFFUL
#define OSL_MAX_SERVICES  0x10000
#define OSL_SERVICES_PATH L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"

typedef enum _OSL_PLACE
{
    OslWaiting,
    OslEntered,
    OslPlaced
} OSL_PLACE;

typedef struct _OSL_SERVICE
{
    ULONG Key;
    ULONG GroupRank;
    ULONG TagRank;
    OSL_PLACE Place;
    PCWSTR Group;
    ULONG GroupChars;
} OSL_SERVICE, *POSL_SERVICE;

typedef struct _OSL_SERVICES
{
    PRG_HIVE Hive;
    PLIST_ENTRY Head;
    ULONG Count;
    OSL_SERVICE Item[ANYSIZE_ARRAY];
} OSL_SERVICES, *POSL_SERVICES;

static
BOOLEAN
OslReadUlong(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_ PULONG Number)
{
    RG_VALUE Value;

    *Number = 0;
    if (!RgFindValue(Hive, Key, Name, &Value) || Value.Type != REG_DWORD || Value.Length != sizeof(ULONG))
        return FALSE;

    *Number = LeUlong(Value.Data);
    return TRUE;
}

/* The next string of a list; the caller starts with Chars = 0 at the start of the data */
static
BOOLEAN
OslNextString(
    _In_ const RG_VALUE* Value,
    _Inout_ PULONG Position,
    _Out_ PCWSTR* String,
    _Out_ PULONG Chars)
{
    PCWSTR Data = (PCWSTR)Value->Data;
    ULONG End = Value->Length / sizeof(WCHAR);
    ULONG i;

    for (i = *Position; i < End && Data[i] != UNICODE_NULL; i++);
    if (i == *Position)
        return FALSE;

    *String = Data + *Position;
    *Chars = i - *Position;
    *Position = min(i + 1, End);
    return TRUE;
}

static
BOOLEAN
OslReadString(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_ PCWSTR* String,
    _Out_ PULONG Chars)
{
    RG_VALUE Value;
    ULONG Position = 0;

    *String = NULL;
    *Chars = 0;
    return RgFindValue(Hive, Key, Name, &Value) &&
           (Value.Type == REG_SZ || Value.Type == REG_EXPAND_SZ || Value.Type == REG_MULTI_SZ) &&
           OslNextString(&Value, &Position, String, Chars);
}

static
BOOLEAN
OslSameText(
    _In_reads_(FirstChars) PCWSTR First,
    _In_ ULONG FirstChars,
    _In_reads_(SecondChars) PCWSTR Second,
    _In_ ULONG SecondChars)
{
    return FirstChars == SecondChars && _wcsnicmp(First, Second, FirstChars) == 0;
}

ULONG
OslFindControlSet(
    _In_ PRG_HIVE Hive)
{
    WCHAR Name[16];
    ULONG Number;
    ULONG Select = RgFindKey(Hive, Hive->Base->RootCell, L"Select");

    if (!OslReadUlong(Hive, Select, L"Default", &Number) || Number > 999)
        return RG_NONE;
    if (!NT_SUCCESS(RtlStringCbPrintfW(Name, sizeof(Name), L"ControlSet%03lu", Number)))
        return RG_NONE;

    return RgFindKey(Hive, Hive->Base->RootCell, Name);
}

static
BOOLEAN
OslIsWanted(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ ULONG BootFlags,
    _In_opt_ PCWSTR FileSystem)
{
    WCHAR Name[OSL_KEY_CHARS];
    ULONG Type, Start, Flags;

    if (!OslReadUlong(Hive, Key, L"Type", &Type) ||
        (Type != SERVICE_KERNEL_DRIVER && Type != SERVICE_FILE_SYSTEM_DRIVER && Type != SERVICE_RECOGNIZER_DRIVER))
    {
        return FALSE;
    }

    if (OslReadUlong(Hive, Key, L"Start", &Start) && Start == SERVICE_BOOT_START)
        return TRUE;
    if (BootFlags != 0 && OslReadUlong(Hive, Key, L"BootFlags", &Flags) && (Flags & BootFlags) != 0)
        return TRUE;

    return FileSystem && RgKeyName(Hive, Key, Name, RTL_NUMBER_OF(Name)) != 0 && _wcsicmp(Name, FileSystem) == 0;
}

static
ULONG
OslGroupRank(
    _In_ const RG_VALUE* Order,
    _In_ const OSL_SERVICE* Service)
{
    PCWSTR Name;
    ULONG Chars, Position, Rank;

    if (!Service->Group)
        return OSL_LAST;
    if (Order->Data)
    {
        for (Position = 0, Rank = 0; OslNextString(Order, &Position, &Name, &Chars); Rank++)
        {
            if (OslSameText(Name, Chars, Service->Group, Service->GroupChars))
                return Rank;
        }
    }

    return OSL_LAST - 1;
}

static
ULONG
OslTagRank(
    _In_ PRG_HIVE Hive,
    _In_ ULONG TagOrder,
    _In_ const OSL_SERVICE* Service)
{
    WCHAR Group[OSL_KEY_CHARS];
    RG_VALUE Value;
    ULONG Tag, Count, i;

    if (!Service->Group ||
        !OslReadUlong(Hive, Service->Key, L"Tag", &Tag) ||
        !NT_SUCCESS(RtlStringCchCopyNW(Group, RTL_NUMBER_OF(Group), Service->Group, Service->GroupChars)) ||
        !RgFindValue(Hive, TagOrder, Group, &Value) ||
        Value.Type != REG_BINARY ||
        Value.Length < sizeof(ULONG))
    {
        return OSL_LAST;
    }

    Count = min(LeUlong(Value.Data), Value.Length / sizeof(ULONG) - 1);
    for (i = 0; i < Count; i++)
    {
        if (LeUlong(Value.Data + (i + 1) * sizeof(ULONG)) == Tag)
            return i;
    }

    return OSL_LAST;
}

static
BOOLEAN
OslGoesBefore(
    _In_ const OSL_SERVICE* First,
    _In_ const OSL_SERVICE* Second)
{
    if (First->GroupRank != Second->GroupRank)
        return First->GroupRank < Second->GroupRank;
    return First->TagRank < Second->TagRank;
}

static
VOID
OslSortServices(
    _Inout_ POSL_SERVICES Services)
{
    OSL_SERVICE Moving;
    ULONG i, j;

    for (i = 1; i < Services->Count; i++)
    {
        Moving = Services->Item[i];
        for (j = i; j != 0 && OslGoesBefore(&Moving, &Services->Item[j - 1]); j--)
            Services->Item[j] = Services->Item[j - 1];
        Services->Item[j] = Moving;
    }
}

static
BOOLEAN
OslJoin(
    _Out_ PUNICODE_STRING String,
    _In_ PCWSTR First,
    _In_reads_(Chars) PCWSTR Second,
    _In_ ULONG Chars,
    _In_ PCWSTR Third)
{
    SIZE_T FirstBytes = wcslen(First) * sizeof(WCHAR);
    SIZE_T SecondBytes = Chars * sizeof(WCHAR);
    SIZE_T ThirdBytes = wcslen(Third) * sizeof(WCHAR);
    SIZE_T Bytes = FirstBytes + SecondBytes + ThirdBytes;

    if (Bytes > UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
        return FALSE;

    String->Buffer = MmHeapAllocate(Bytes + sizeof(WCHAR));
    if (!String->Buffer)
        return FALSE;

    RtlCopyMemory(String->Buffer, First, FirstBytes);
    RtlCopyMemory((PUCHAR)String->Buffer + FirstBytes, Second, SecondBytes);
    RtlCopyMemory((PUCHAR)String->Buffer + FirstBytes + SecondBytes, Third, ThirdBytes);
    String->Buffer[Bytes / sizeof(WCHAR)] = UNICODE_NULL;
    String->Length = (USHORT)Bytes;
    String->MaximumLength = (USHORT)(Bytes + sizeof(WCHAR));
    return TRUE;
}

static
BOOLEAN
OslAppendDriver(
    _In_ POSL_SERVICES Services,
    _In_ ULONG Key)
{
    WCHAR Name[OSL_KEY_CHARS];
    PBOOT_DRIVER_LIST_ENTRY Entry;
    PCWSTR Path;
    ULONG NameChars, PathChars;
    BOOLEAN HasPath;

    NameChars = RgKeyName(Services->Hive, Key, Name, RTL_NUMBER_OF(Name));
    if (NameChars == 0)
        return FALSE;

    Entry = MmHeapAllocate(sizeof(*Entry));
    if (!Entry)
        return FALSE;
    RtlZeroMemory(Entry, sizeof(*Entry));

    HasPath = OslReadString(Services->Hive, Key, L"ImagePath", &Path, &PathChars);
    if (!OslJoin(&Entry->RegistryPath, OSL_SERVICES_PATH, Name, NameChars, L"") ||
        !(HasPath ? OslJoin(&Entry->FilePath, L"", Path, PathChars, L"")
                  : OslJoin(&Entry->FilePath, L"system32\\drivers\\", Name, NameChars, L".sys")))
    {
        return FALSE;
    }

    InsertTailList(Services->Head, &Entry->Link);
    return TRUE;
}

static
BOOLEAN
OslPlaceService(
    _In_ POSL_SERVICES Services,
    _In_ ULONG Index);

static
BOOLEAN
OslPlaceNeeded(
    _In_ POSL_SERVICES Services,
    _In_ ULONG Index,
    _In_ BOOLEAN Groups)
{
    WCHAR Name[OSL_KEY_CHARS];
    POSL_SERVICE Other;
    RG_VALUE Value;
    PCWSTR Needed;
    ULONG Chars, NameChars, i;
    ULONG Position = 0;
    BOOLEAN Same;

    if (!RgFindValue(Services->Hive,
                     Services->Item[Index].Key,
                     Groups ? L"DependOnGroup" : L"DependOnService",
                     &Value) ||
        (Value.Type != REG_MULTI_SZ && Value.Type != REG_SZ))
    {
        return TRUE;
    }

    while (OslNextString(&Value, &Position, &Needed, &Chars))
    {
        for (i = 0; i < Services->Count; i++)
        {
            Other = &Services->Item[i];
            if (Other->Place != OslWaiting)
                continue;

            if (Groups)
            {
                Same = Other->Group && OslSameText(Other->Group, Other->GroupChars, Needed, Chars);
            }
            else
            {
                NameChars = RgKeyName(Services->Hive, Other->Key, Name, RTL_NUMBER_OF(Name));
                Same = OslSameText(Name, NameChars, Needed, Chars);
            }

            if (Same && !OslPlaceService(Services, i))
                return FALSE;
        }
    }

    return TRUE;
}

/* What a driver needs goes in first; drivers that need each other keep their order */
static
BOOLEAN
OslPlaceService(
    _In_ POSL_SERVICES Services,
    _In_ ULONG Index)
{
    POSL_SERVICE Service = &Services->Item[Index];

    ASSERT(Index < Services->Count);
    ASSERT(Service->Place == OslWaiting);
    Service->Place = OslEntered;
    if (!OslPlaceNeeded(Services, Index, TRUE) ||
        !OslPlaceNeeded(Services, Index, FALSE) ||
        !OslAppendDriver(Services, Service->Key))
    {
        return FALSE;
    }

    ASSERT(Service->Place == OslEntered);
    Service->Place = OslPlaced;
    return TRUE;
}

BOOLEAN
OslListBootDrivers(
    _In_ PRG_HIVE Hive,
    _In_ ULONG ControlSet,
    _In_ ULONG BootFlags,
    _In_opt_ PCWSTR FileSystem,
    _Inout_ PLIST_ENTRY Head)
{
    POSL_SERVICES Services;
    POSL_SERVICE Service;
    RG_VALUE GroupOrder;
    ULONG Root, Control, TagOrder, Key, Index;
    ULONG Count = 0;
    BOOLEAN Listed = TRUE;

    Root = RgFindKey(Hive, ControlSet, L"Services");
    Control = RgFindKey(Hive, ControlSet, L"Control");
    TagOrder = RgFindKey(Hive, Control, L"GroupOrderList");
    if (Root == RG_NONE)
        return FALSE;
    if (!RgFindValue(Hive, RgFindKey(Hive, Control, L"ServiceGroupOrder"), L"List", &GroupOrder) ||
        GroupOrder.Type != REG_MULTI_SZ)
    {
        return FALSE;
    }

    for (Index = 0; Index < OSL_MAX_SERVICES && (Key = RgKeyAt(Hive, Root, Index)) != RG_NONE; Index++)
        Count += OslIsWanted(Hive, Key, BootFlags, FileSystem);

    Services = FwAllocate(FIELD_OFFSET(OSL_SERVICES, Item) + (Count + 1) * sizeof(OSL_SERVICE));
    if (!Services)
        return FALSE;
    Services->Hive = Hive;
    Services->Head = Head;
    Services->Count = 0;

    for (Index = 0; Services->Count < Count && (Key = RgKeyAt(Hive, Root, Index)) != RG_NONE; Index++)
    {
        if (!OslIsWanted(Hive, Key, BootFlags, FileSystem))
            continue;

        Service = &Services->Item[Services->Count++];
        Service->Key = Key;
        Service->Place = OslWaiting;
        OslReadString(Hive, Key, L"Group", &Service->Group, &Service->GroupChars);
        Service->GroupRank = OslGroupRank(&GroupOrder, Service);
        Service->TagRank = OslTagRank(Hive, TagOrder, Service);
    }
    ASSERT(Services->Count == Count);

    OslSortServices(Services);
    for (Index = 0; Index < Services->Count && Listed; Index++)
    {
        if (Services->Item[Index].Place == OslWaiting)
            Listed = OslPlaceService(Services, Index);
    }

    FwFree(Services);
    return Listed;
}
