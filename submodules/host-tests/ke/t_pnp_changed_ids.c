/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that returns with other IDs keeps its driver unless the driver database rules it out, and a
 *              choice that a failure cut short stays open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include "ntos/io/pnpmgr/pnpdrvdb.c"
#include <hostrt.h>

#define DATABASE   L"\\Registry\\Machine\\System\\DriverDatabase"
#define SERVICES   L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define CLASSES    L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\"
#define CLASS_ONE  L"{4d36e97d-e325-11ce-bfc1-08002be10318}"
#define INSTANCE   L"Instance"
#define DRIVER_KEY CLASS_ONE L"\\0007"

typedef struct _VALUE
{
    BOOLEAN Used;
    WCHAR Name[64];
    ULONG Type, Length;
    UCHAR Data[256];
} VALUE;

typedef struct _KEY
{
    BOOLEAN Used;
    WCHAR Path[256];
    VALUE Values[16];
} KEY;

typedef struct _CASE
{
    PCSTR Name;
    PCWSTR Ids;
    ULONG IdsLength;
    PCWSTR InfPath, Section, SectionExt;
    BOOLEAN Recorded;
    ULONG Start;
    PCWSTR Service;
    ULONG Flags;
    BOOLEAN Booting;
} CASE;

#define IDS(s) s, sizeof(s)

static const CASE Cases[] =
{
    { "an unknown ID in front",           IDS(L"NEW\0ONE\0"),  L"one.inf",  L"Section1", NULL,  TRUE,  3, L"first",  0 },
    { "no configuration ID",              IDS(L"NEW\0ONE\0"),  L"one.inf",  L"Section1", NULL,  FALSE, 3, L"first",  0 },
    { "no configuration ID, decorated",   IDS(L"NEW\0ONE\0"),  L"one.inf",  L"Section",  L"1",  FALSE, 3, L"first",  0 },
    { "another driver",                   IDS(L"TWO\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  3, L"second", 0 },
    { "another driver, no configuration", IDS(L"TWO\0"),       L"one.inf",  L"Section1", NULL,  FALSE, 3, L"second", 0 },
    { "another driver at boot",           IDS(L"TWO\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  0, L"first",  CONFIGFLAG_REINSTALL, TRUE },
    { "another boot driver",              IDS(L"SIX\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  0, L"third",  0, TRUE },
    { "another normal driver at boot",    IDS(L"TWO\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  3, L"second", 0, TRUE },
    { "another driver after the boot",    IDS(L"TWO\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  0, L"second", 0 },
    { "no driver",                        IDS(L"NEW\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  3, NULL,      0 },
    { "no driver at boot",                IDS(L"NEW\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  0, L"first",  CONFIGFLAG_REINSTALL, TRUE },
    { "no driver after the boot",         IDS(L"NEW\0"),       L"one.inf",  L"Section1", NULL,  TRUE,  0, NULL,      0 },
    { "INF unknown, no driver",           IDS(L"NEW\0"),       L"oem9.inf", L"Section1", NULL,  FALSE, 3, L"first",  0 },
    { "INF unknown, inbox driver",        IDS(L"TWO\0"),       L"oem9.inf", L"Section1", NULL,  FALSE, 3, L"first",  0 },
    { "a driver without a service",       IDS(L"THREE\0"),     L"one.inf",  L"Section1", NULL,  TRUE,  3, NULL,      0 },
    { "the same at boot",                 IDS(L"THREE\0"),     L"one.inf",  L"Section1", NULL,  TRUE,  0, L"first",  CONFIGFLAG_REINSTALL, TRUE },
    { "a service not installed",          IDS(L"FOUR\0"),      L"one.inf",  L"Section1", NULL,  TRUE,  3, NULL,      0 },
    { "the same at boot",                 IDS(L"FOUR\0"),      L"one.inf",  L"Section1", NULL,  TRUE,  0, L"first",  CONFIGFLAG_REINSTALL, TRUE },
    { "a driver for the first time",      IDS(L"ONE\0"),       NULL,        NULL,        NULL,  FALSE, 3, L"first",  0 },
    { "still no driver",                  IDS(L"NEW\0"),       NULL,        NULL,        NULL,  FALSE, 3, NULL,      0 },
    { "a damaged database entry",         IDS(L"FIVE\0"),      L"one.inf",  L"Section1", NULL,  TRUE,  3, L"first",  CONFIGFLAG_REINSTALL },
    { "a driver of another class",        IDS(L"SEVEN\0"),     L"one.inf",  L"Section1", NULL,  TRUE,  3, L"second", 0 },
};

PDEVICE_NODE IopRootDeviceNode;
BOOLEAN PnPBootDriversInitialized;
static KEY Keys[48];
static KEY Expected[RTL_NUMBER_OF(Keys)];
static LONG ReadFailAfter, WriteFailAfter;
static ULONG Opens, Closes;

static BOOLEAN ReadFails(VOID)
{
    return ReadFailAfter >= 0 && ReadFailAfter-- == 0;
}

static BOOLEAN WriteFails(VOID)
{
    return WriteFailAfter >= 0 && WriteFailAfter-- == 0;
}

static KEY *FindKey(PCWSTR Path)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Keys); Index++)
    {
        if (Keys[Index].Used && !_wcsicmp(Keys[Index].Path, Path))
            return &Keys[Index];
    }
    return NULL;
}

static KEY *AddKey(PCWSTR Path)
{
    ULONG Index;

    HOST_CHECK(wcslen(Path) < RTL_NUMBER_OF(Keys->Path));
    for (Index = 0; Index < RTL_NUMBER_OF(Keys) && Keys[Index].Used; Index++);
    HOST_CHECK(Index < RTL_NUMBER_OF(Keys));
    RtlZeroMemory(&Keys[Index], sizeof(Keys[Index]));
    Keys[Index].Used = TRUE;
    RtlStringCbCopyW(Keys[Index].Path, sizeof(Keys[Index].Path), Path);
    return &Keys[Index];
}

static VALUE *FindValue(KEY *Key, PCWSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Key->Values); Index++)
    {
        if (Key->Values[Index].Used && !_wcsicmp(Key->Values[Index].Name, Name))
            return &Key->Values[Index];
    }
    return NULL;
}

static void SetValue(KEY *Key, PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length)
{
    VALUE *Value = FindValue(Key, Name);
    ULONG Index;

    if (!Value)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Key->Values) && Key->Values[Index].Used; Index++);
        HOST_CHECK(Index < RTL_NUMBER_OF(Key->Values));
        Value = &Key->Values[Index];
    }
    HOST_CHECK(Length <= sizeof(Value->Data));
    Value->Used = TRUE;
    RtlStringCbCopyW(Value->Name, sizeof(Value->Name), Name);
    Value->Type = Type;
    Value->Length = Length;
    RtlCopyMemory(Value->Data, Data, Length);
}

static void SetString(KEY *Key, PCWSTR Name, PCWSTR Text)
{
    SetValue(Key, Name, REG_SZ, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
}

static KEY *CheckHandle(HANDLE Handle)
{
    KEY *Key = Handle;

    HOST_CHECK(Key >= Keys && Key < Keys + RTL_NUMBER_OF(Keys));
    return Key;
}

static NTSTATUS OpenKey(PHANDLE Handle, HANDLE Parent, PCUNICODE_STRING Name, BOOLEAN Create, PULONG Disposition)
{
    WCHAR Path[512] = L"";
    KEY *Key;

    *Handle = NULL;
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Parent)
    {
        RtlStringCbCopyW(Path, sizeof(Path), CheckHandle(Parent)->Path);
        RtlStringCbCatW(Path, sizeof(Path), L"\\");
    }
    RtlStringCbCatNW(Path, sizeof(Path), Name->Buffer, Name->Length);
    Key = FindKey(Path);
    if (Disposition)
        *Disposition = Key ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
    if (!Key && Create)
        Key = AddKey(Path);
    if (!Key)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Handle = Key;
    ++Opens;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopOpenRegistryKeyEx(PHANDLE Handle, HANDLE Parent, PUNICODE_STRING Name, ACCESS_MASK Access)
{
    (void)Access;
    return OpenKey(Handle, Parent, Name, FALSE, NULL);
}

NTSTATUS NTAPI IopCreateRegistryKeyEx(PHANDLE Handle, HANDLE Parent, PUNICODE_STRING Name, ACCESS_MASK Access,
                                      ULONG Options, PULONG Disposition)
{
    (void)Access; (void)Options;
    return OpenKey(Handle, Parent, Name, TRUE, Disposition);
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    (void)Access; (void)TitleIndex; (void)Class; (void)Options;
    return OpenKey(Handle, Attributes->RootDirectory, Attributes->ObjectName, TRUE, Disposition);
}

NTSTATUS NTAPI IopCreateDeviceKeyPath(PCUNICODE_STRING Path, ULONG Options, PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(INSTANCE);

    (void)Path; (void)Options;
    return OpenKey(Handle, NULL, &Name, FALSE, NULL);
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    CheckHandle(Handle);
    ++Closes;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwDeleteKey(HANDLE Handle)
{
    CheckHandle(Handle)->Used = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwEnumerateKey(HANDLE Handle, ULONG Index, KEY_INFORMATION_CLASS Class, PVOID Data, ULONG Length, PULONG Result)
{
    (void)Index; (void)Class; (void)Data; (void)Length; (void)Result;
    CheckHandle(Handle);
    return STATUS_NO_MORE_ENTRIES;
}

NTSTATUS NTAPI ZwQueryKey(HANDLE Handle, KEY_INFORMATION_CLASS Class, PVOID Data, ULONG Length, PULONG Result)
{
    KEY *Key = CheckHandle(Handle);
    PKEY_NAME_INFORMATION Information = Data;

    HOST_CHECK(Class == KeyNameInformation);
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    *Result = FIELD_OFFSET(KEY_NAME_INFORMATION, Name) + wcslen(Key->Path) * sizeof(WCHAR);
    if (Length < *Result)
        return STATUS_BUFFER_TOO_SMALL;
    Information->NameLength = wcslen(Key->Path) * sizeof(WCHAR);
    RtlCopyMemory(Information->Name, Key->Path, Information->NameLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwDeleteValueKey(HANDLE Handle, PUNICODE_STRING Name)
{
    VALUE *Value = FindValue(CheckHandle(Handle), Name->Buffer);

    if (WriteFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Value->Used = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Handle, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Length)
{
    (void)Index;
    if (WriteFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    SetValue(CheckHandle(Handle), Name->Buffer, Type, Data, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Handle, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Data,
                               ULONG Length, PULONG Result)
{
    VALUE *Value = FindValue(CheckHandle(Handle), Name->Buffer);
    PKEY_VALUE_PARTIAL_INFORMATION Partial = Data;

    HOST_CHECK(Class == KeyValuePartialInformation);
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Result = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Value->Length;
    if (Length < *Result)
        return STATUS_BUFFER_TOO_SMALL;
    Partial->Type = Value->Type;
    Partial->DataLength = Value->Length;
    RtlCopyMemory(Partial->Data, Value->Data, Value->Length);
    return STATUS_SUCCESS;
}

static ULONG FullSize(const VALUE *Value)
{
    return sizeof(KEY_VALUE_FULL_INFORMATION) + (wcslen(Value->Name) + 1) * sizeof(WCHAR) + Value->Length;
}

static void FillFull(PKEY_VALUE_FULL_INFORMATION Information, const VALUE *Value)
{
    Information->Type = Value->Type;
    Information->NameLength = wcslen(Value->Name) * sizeof(WCHAR);
    RtlCopyMemory(Information->Name, Value->Name, Information->NameLength);
    Information->DataOffset = FullSize(Value) - Value->Length;
    Information->DataLength = Value->Length;
    RtlCopyMemory((PUCHAR)Information + Information->DataOffset, Value->Data, Value->Length);
}

NTSTATUS NTAPI ZwEnumerateValueKey(HANDLE Handle, ULONG Index, KEY_VALUE_INFORMATION_CLASS Class, PVOID Data,
                                   ULONG Length, PULONG Result)
{
    KEY *Key = CheckHandle(Handle);
    ULONG Slot;

    HOST_CHECK(Class == KeyValueFullInformation);
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Slot = 0; Slot < RTL_NUMBER_OF(Key->Values); Slot++)
    {
        if (Key->Values[Slot].Used && Index-- == 0)
            break;
    }
    if (Slot == RTL_NUMBER_OF(Key->Values))
        return STATUS_NO_MORE_ENTRIES;
    *Result = FullSize(&Key->Values[Slot]);
    if (Length < *Result)
        return STATUS_BUFFER_TOO_SMALL;
    FillFull(Data, &Key->Values[Slot]);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopGetRegistryValue(HANDLE Handle, PWSTR Name, PKEY_VALUE_FULL_INFORMATION *Result)
{
    VALUE *Value = FindValue(CheckHandle(Handle), Name);

    *Result = NULL;
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Result = ExAllocatePoolWithTag(PagedPool, FullSize(Value), TAG_IO);
    if (!*Result)
        return STATUS_INSUFFICIENT_RESOURCES;
    FillFull(*Result, Value);
    return STATUS_SUCCESS;
}

static PCWSTR PropertyName(const DEVPROPKEY *Key)
{
    if (Key->pid == DEVPKEY_Device_ConfigurationId.pid && IsEqualGUID(&Key->fmtid, &DEVPKEY_Device_ConfigurationId.fmtid))
        return L"ConfigurationId";
    return L"DriverRank";
}

NTSTATUS NTAPI IoGetDevicePropertyData(PDEVICE_OBJECT Pdo, CONST DEVPROPKEY *Key, LCID Lcid, ULONG Flags, ULONG Size,
                                       PVOID Data, PULONG Required, PDEVPROPTYPE Type)
{
    VALUE *Value = FindValue(FindKey(INSTANCE), PropertyName(Key));

    (void)Pdo; (void)Lcid; (void)Flags;
    if (ReadFails())
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(Size >= Value->Length);
    RtlCopyMemory(Data, Value->Data, Value->Length);
    *Required = Value->Length;
    *Type = DEVPROP_TYPE_STRING;
    return STATUS_SUCCESS;
}

NTSTATUS PiSetInstanceProperty(HANDLE Handle, CONST DEVPROPKEY *Key, DEVPROPTYPE Type, ULONG Size, PVOID Data)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (Type != DEVPROP_TYPE_EMPTY)
    {
        if (WriteFails())
            return STATUS_INSUFFICIENT_RESOURCES;
        SetValue(CheckHandle(Handle), PropertyName(Key), REG_BINARY, Data, Size);
        return STATUS_SUCCESS;
    }
    RtlInitUnicodeString(&Name, PropertyName(Key));
    Status = ZwDeleteValueKey(Handle, &Name);
    return Status == STATUS_OBJECT_NAME_NOT_FOUND ? STATUS_SUCCESS : Status;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    (void)Time;
    RtlZeroMemory(Fields, sizeof(*Fields));
}

size_t wcsnlen(const WCHAR *Text, size_t Limit)
{
    size_t Length;

    for (Length = 0; Length < Limit && Text[Length]; Length++);
    return Length;
}

BOOLEAN PnpSwIsDevice(_In_ PDEVICE_OBJECT DeviceObject)
{
    (void)DeviceObject;
    return FALSE;
}

static void AddDriver(PCWSTR Id, PCWSTR Inf, PCWSTR Section, PCWSTR Service, BOOLEAN Damaged)
{
    static const UCHAR Match[4] = { 1, 0xFF, 0, 0 };
    UCHAR Version[48] = { 0 };
    GUID Class = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
    WCHAR Path[256];
    KEY *Key;

    RtlStringCbPrintfW(Path, sizeof(Path), DATABASE L"\\DeviceIds\\%s", Id);
    SetValue(AddKey(Path), Inf, REG_BINARY, Match, sizeof(Match));
    if (Damaged)
        return;
    RtlStringCbPrintfW(Path, sizeof(Path), DATABASE L"\\DriverInfFiles\\%s", Inf);
    SetString(AddKey(Path), L"Active", Inf);
    RtlStringCbPrintfW(Path, sizeof(Path), DATABASE L"\\DriverPackages\\%s", Inf);
    Key = AddKey(Path);
    if (!_wcsicmp(Id, L"SEVEN"))
        Class.Data1++;
    RtlCopyMemory(Version + 8, &Class, sizeof(Class));
    SetValue(Key, L"Version", REG_BINARY, Version, sizeof(Version));
    RtlStringCbPrintfW(Path, sizeof(Path), DATABASE L"\\DriverPackages\\%s\\Descriptors\\%s", Inf, Id);
    SetString(AddKey(Path), L"Configuration", Section);
    RtlStringCbPrintfW(Path, sizeof(Path), DATABASE L"\\DriverPackages\\%s\\Configurations\\%s", Inf, Section);
    Key = AddKey(Path);
    if (Service)
        SetString(Key, L"Service", Service);
}

static void Prepare(const CASE *Case)
{
    static const ULONG OnDemand = 3, Boot = 0;
    BOOLEAN Requested = FALSE;
    KEY *Key;

    PnPBootDriversInitialized = !Case->Booting;
    RtlZeroMemory(Keys, sizeof(Keys));
    AddKey(DATABASE);
    AddDriver(L"ONE", L"one.inf", L"Section1", L"first", FALSE);
    AddDriver(L"TWO", L"two.inf", L"Section2", L"second", FALSE);
    AddDriver(L"THREE", L"three.inf", L"Section3", NULL, FALSE);
    AddDriver(L"FOUR", L"four.inf", L"Section4", L"absent", FALSE);
    AddDriver(L"SIX", L"six.inf", L"Section6", L"third", FALSE);
    AddDriver(L"SEVEN", L"seven.inf", L"Section7", L"second", FALSE);
    AddDriver(L"FIVE", L"five.inf", L"Section5", L"second", TRUE);
    SetValue(AddKey(SERVICES L"first"), L"Start", REG_DWORD, &Case->Start, sizeof(Case->Start));
    SetValue(AddKey(SERVICES L"second"), L"Start", REG_DWORD, &OnDemand, sizeof(OnDemand));
    SetValue(AddKey(SERVICES L"third"), L"Start", REG_DWORD, &Boot, sizeof(Boot));

    Key = AddKey(INSTANCE);
    SetValue(Key, L"HardwareID", REG_MULTI_SZ, Case->Ids, Case->IdsLength);
    ReadFailAfter = WriteFailAfter = HostPoolFailAfter = -1;
    HOST_CHECK(IopRequestDriverChoice(Key, &Requested) && Requested);
    if (!Case->InfPath)
        return;
    SetString(Key, L"Service", L"first");
    SetString(Key, L"ClassGUID", CLASS_ONE);
    SetString(Key, L"Driver", DRIVER_KEY);
    SetString(Key, L"UpperFilters", L"filter");
    if (Case->Recorded)
        SetString(Key, L"ConfigurationId", L"one.inf:ONE,Section1");

    Key = AddKey(CLASSES DRIVER_KEY);
    SetString(Key, L"InfPath", Case->InfPath);
    SetString(Key, L"InfSection", Case->Section);
    if (Case->SectionExt)
        SetString(Key, L"InfSectionExt", Case->SectionExt);
}

static void Return(void)
{
    static DEVICE_NODE Bus, Node;
    static DEVICE_OBJECT Pdo;

    Node.Parent = &Bus;
    Node.PhysicalDeviceObject = &Pdo;
    RtlInitUnicodeString(&Node.InstancePath, L"PCI\\TEST\\1");
    Opens = Closes = HostPoolAllocations = HostPoolFrees = 0;
    IopConfigureDeviceFromDriverDatabase(&Node, TRUE, TRUE);
    HOST_CHECK_MSG(Opens == Closes, "opened %u keys, closed %u", (unsigned)Opens, (unsigned)Closes);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees",
                   (unsigned)HostPoolAllocations, (unsigned)HostPoolFrees);
}

static BOOLEAN HasService(PCWSTR Service)
{
    VALUE *Value = FindValue(FindKey(INSTANCE), L"Service");

    return Service ? Value && !_wcsicmp((PCWSTR)Value->Data, Service) : !Value;
}

static void CheckKept(const CASE *Case, PCSTR Failure, LONG After)
{
    KEY *Key = FindKey(INSTANCE);

    if (!Case->InfPath)
        return;
    HOST_CHECK_MSG(FindKey(CLASSES DRIVER_KEY) != NULL, "%s, %s %d: the driver key is gone", Case->Name, Failure, (int)After);
    HOST_CHECK_MSG(FindValue(Key, L"Driver") && FindValue(Key, L"ClassGUID") && FindValue(Key, L"UpperFilters"),
                   "%s, %s %d: the driver stays, its settings do not", Case->Name, Failure, (int)After);
}

static ULONG InstanceFlags(void)
{
    VALUE *Flags = FindValue(FindKey(INSTANCE), L"ConfigFlags");

    return Flags ? *(ULONG *)Flags->Data : 0;
}

static ULONG CountValues(const KEY *Key)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < RTL_NUMBER_OF(Key->Values); Index++)
        Count += Key->Values[Index].Used;
    return Count;
}

/* The same keys with the same values as after the run without a failure */
static BOOLEAN IsExpected(void)
{
    ULONG Index, Slot;
    VALUE *Value;
    KEY *Key;

    for (Index = 0; Index < RTL_NUMBER_OF(Expected); Index++)
    {
        if (!Expected[Index].Used)
            continue;
        Key = FindKey(Expected[Index].Path);
        if (!Key || CountValues(Key) != CountValues(&Expected[Index]))
            return FALSE;
        for (Slot = 0; Slot < RTL_NUMBER_OF(Key->Values); Slot++)
        {
            if (!Expected[Index].Values[Slot].Used)
                continue;
            Value = FindValue(Key, Expected[Index].Values[Slot].Name);
            if (!Value || Value->Type != Expected[Index].Values[Slot].Type ||
                Value->Length != Expected[Index].Values[Slot].Length ||
                memcmp(Value->Data, Expected[Index].Values[Slot].Data, Value->Length))
            {
                return FALSE;
            }
        }
    }
    return TRUE;
}

static void CheckCase(const CASE *Case)
{
    Prepare(Case);
    Return();
    HOST_CHECK_MSG(HasService(Case->Service), "%s: the device has the wrong driver", Case->Name);
    HOST_CHECK_MSG(InstanceFlags() == Case->Flags, "%s: flags %x", Case->Name, (unsigned)InstanceFlags());
    if (HasService(L"first"))
        CheckKept(Case, "no failure", 0);
    RtlCopyMemory(Expected, Keys, sizeof(Expected));
}

static void CheckFailures(const CASE *Case, PCSTR Name, LONG *Counter)
{
    LONG After;

    for (After = 0; ; After++)
    {
        Prepare(Case);
        *Counter = After;
        Return();
        if (*Counter >= 0)
            break;
        HOST_CHECK_MSG(HasService(L"first") || HasService(Case->Service) || !Case->InfPath, "%s, %s %d: the device lost its driver",
                       Case->Name, Name, (int)After);
        HOST_CHECK_MSG(IsExpected() || (InstanceFlags() & CONFIGFLAG_REINSTALL), "%s, %s %d: the choice is lost",
                       Case->Name, Name, (int)After);
        if (HasService(L"first") && Case->Service)
            CheckKept(Case, Name, After);
    }
    *Counter = -1;
    HOST_CHECK(After > 0 || Counter == &WriteFailAfter);
}

/* New IDs are stored only after a request that was written */
static void CheckRequest(void)
{
    static const ULONG Asked = CONFIGFLAG_REINSTALL | CONFIGFLAG_MANUAL_INSTALL;
    BOOLEAN Requested;

    Prepare(&Cases[0]);
    FindValue(FindKey(INSTANCE), L"ConfigFlags")->Used = FALSE;
    Requested = FALSE;
    WriteFailAfter = 0;
    HOST_CHECK(!IopRequestDriverChoice(FindKey(INSTANCE), &Requested) && !Requested);
    ReadFailAfter = 0;
    HOST_CHECK(!IopRequestDriverChoice(FindKey(INSTANCE), &Requested) && !Requested);
    HOST_CHECK(InstanceFlags() == 0);

    SetValue(FindKey(INSTANCE), L"ConfigFlags", REG_DWORD, &Asked, sizeof(Asked));
    HOST_CHECK(IopRequestDriverChoice(FindKey(INSTANCE), &Requested) && !Requested);
    HOST_CHECK(InstanceFlags() == Asked);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        CheckCase(&Cases[Index]);
        CheckFailures(&Cases[Index], "failed read", &ReadFailAfter);
        CheckFailures(&Cases[Index], "failed allocation", &HostPoolFailAfter);
        CheckFailures(&Cases[Index], "failed write", &WriteFailAfter);
    }
    CheckRequest();
    return HOST_CHECK_DONE();
}
