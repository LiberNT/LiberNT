/*
 * PROJECT:     LiberNT Boot Configuration Data Store Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command line editor of boot configuration data stores
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <wchar.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <winioctl.h>
#include <objbase.h>
#include <ndk/exfuncs.h>
#include <ndk/cmfuncs.h>
#include <ndk/rtlfuncs.h>
#include <strsafe.h>
#include <conutils.h>
#include <bcddev.h>

#define ID_CHARS                39
#define NAME_CHARS              64
#define VALUE_CHARS             1024
#define ELEMENTS_MAX            256
#define OBJECTS_MAX             512
#define LIST_MAX                128
#define NAME_COLUMN             24
#define LOAD_ATTEMPTS           50
#define LOAD_RETRY_MS           100
#define STORE_NAME_CHARS        16

#define BOOTMGR_ID              L"{9dea862c-5cdd-4e70-acc1-f32b344d4795}"
#define STORE_KEY_NAME          L"BCD00000000"

#define ELEMENT_DESCRIPTION     0x12000004
#define ELEMENT_DISPLAY_ORDER   0x24000001
#define ELEMENT_BOOT_SEQUENCE   0x24000002
#define ELEMENT_DEFAULT         0x23000003
#define ELEMENT_TIMEOUT         0x25000004
#define ELEMENT_TOOLS_ORDER     0x24000010
#define ELEMENT_IN_MEMORY_SETTINGS 0x17000077
#define ELEMENT_BOOT_DEBUG      0x16000010
#define ELEMENT_BOOT_EMS        0x16000020
#define ELEMENT_DEBUG           0x260000A0
#define ELEMENT_EMS             0x260000B0

#define FORMAT_DEVICE           1
#define FORMAT_STRING           2
#define FORMAT_OBJECT           3
#define FORMAT_OBJECT_LIST      4
#define FORMAT_INTEGER          5
#define FORMAT_BOOLEAN          6
#define FORMAT_INTEGER_LIST     7

#define ELEMENT_CLASS(e)        ((e) >> 28)
#define ELEMENT_FORMAT(e)       (((e) >> 24) & 0xF)
#define OBJECT_CLASS(t)         ((t) >> 28)
#define OBJECT_IMAGE(t)         (((t) >> 20) & 0xF)
#define OBJECT_APPLICATION(t)   ((t) & 0xFFFFF)

#define CLASS_LIBRARY           1
#define CLASS_APPLICATION       2
#define CLASS_DEVICE            3
#define CLASS_OBJECT_APP        1
#define CLASS_OBJECT_INHERIT    2

#define APP_FWBOOTMGR           1
#define APP_BOOTMGR             2
#define APP_OSLOADER            3

#define TYPE_FWBOOTMGR          0x10100001
#define TYPE_BOOTMGR            0x10100002
#define TYPE_OSLOADER           0x10200003
#define TYPE_RESUME             0x10200004
#define TYPE_MEMDIAG            0x10200005
#define TYPE_BOOTSECTOR         0x10400008
#define TYPE_STARTUP            0x10400009
#define TYPE_INHERIT_LIBRARY    0x20100000
#define TYPE_INHERIT_APP        0x20200000
#define TYPE_DEVICE             0x30000000
#define IMAGE_FIRMWARE          1
#define IMAGE_BOOT_APP          2

#define RUN_HELP                L"Run \"bcdedit /?\" for command line assistance.\n"

typedef struct _WELL_KNOWN
{
    PCWSTR Alias;
    PCWSTR Id;
    ULONG Type;
    PCWSTR Title;
} WELL_KNOWN;

typedef struct _ELEMENT_NAME
{
    ULONG Id;
    PCWSTR Name;
} ELEMENT_NAME;

typedef struct _VALUE_NAME
{
    ULONG Element;
    ULONGLONG Value;
    PCWSTR Name;
} VALUE_NAME;

typedef struct _OBJECT_ENTRY
{
    WCHAR Id[ID_CHARS];
    ULONG Type;
} OBJECT_ENTRY, *POBJECT_ENTRY;

typedef struct _NAMED_TYPE
{
    PCWSTR Name;
    ULONG Type;
} NAMED_TYPE;

static const WELL_KNOWN WellKnown[] =
{
    { L"{fwbootmgr}", L"{a5a30fa2-3d06-4e9f-b5f4-a01df9d1fcba}", TYPE_FWBOOTMGR, NULL },
    { L"{bootmgr}", BOOTMGR_ID, TYPE_BOOTMGR, NULL },
    { L"{memdiag}", L"{b2721d73-1db4-4c62-bf78-c548a880142d}", TYPE_MEMDIAG, NULL },
    { L"{ramdiskoptions}", L"{ae5534e0-a924-466c-b836-758539a3ee3a}", TYPE_DEVICE, L"Setup Ramdisk Options" },
    { L"{globalsettings}", L"{7ea2e1ac-2e61-4728-aaa3-896d9d0a9f0e}", TYPE_INHERIT_LIBRARY, L"Global Settings" },
    { L"{dbgsettings}", L"{4636856e-540f-4170-a130-a84776f4c654}", TYPE_INHERIT_LIBRARY, L"Debugger Settings" },
    { L"{emssettings}", L"{0ce4991b-e6b3-4b16-b23c-5e0d9250e5d9}", TYPE_INHERIT_LIBRARY, L"EMS Settings" },
    { L"{badmemory}", L"{5189b25c-5558-4bf2-bca4-289b11bd29e2}", TYPE_INHERIT_LIBRARY, L"RAM Defects" },
    { L"{bootloadersettings}", L"{6efb52bf-1766-41db-a6b3-0ee5eff72bd7}", TYPE_INHERIT_APP | APP_OSLOADER,
      L"Boot Loader Settings" },
    { L"{hypervisorsettings}", L"{7ff607e0-4395-11db-b0de-0800200c9a66}", TYPE_INHERIT_APP | APP_OSLOADER,
      L"Hypervisor Settings" },
    { L"{resumeloadersettings}", L"{1afa9c49-16ab-4a5c-901b-212802da9460}", TYPE_INHERIT_APP | 4,
      L"Resume Loader Settings" },
};

static const NAMED_TYPE TypeTitles[] =
{
    { L"Firmware Boot Manager", TYPE_FWBOOTMGR },
    { L"Windows Boot Manager", TYPE_BOOTMGR },
    { L"Windows Boot Loader", TYPE_OSLOADER },
    { L"Resume from Hibernate", TYPE_RESUME },
    { L"Windows Memory Tester", TYPE_MEMDIAG },
    { L"Real-mode Boot Sector", TYPE_BOOTSECTOR },
};

static const NAMED_TYPE ApplicationTypes[] =
{
    { L"osloader", TYPE_OSLOADER },
    { L"resume", TYPE_RESUME },
    { L"bootsector", TYPE_BOOTSECTOR },
    { L"startup", TYPE_STARTUP },
};

static const NAMED_TYPE InheritTypes[] =
{
    { L"fwbootmgr", TYPE_INHERIT_APP | APP_FWBOOTMGR },
    { L"bootmgr", TYPE_INHERIT_APP | APP_BOOTMGR },
    { L"osloader", TYPE_INHERIT_APP | APP_OSLOADER },
    { L"resume", TYPE_INHERIT_APP | 4 },
    { L"memdiag", TYPE_INHERIT_APP | 5 },
};

static const ELEMENT_NAME LibraryElements[] =
{
    { 0x11000001, L"device" },
    { 0x12000002, L"path" },
    { 0x12000004, L"description" },
    { 0x12000005, L"locale" },
    { 0x14000006, L"inherit" },
    { 0x15000007, L"truncatememory" },
    { 0x14000008, L"recoverysequence" },
    { 0x16000009, L"recoveryenabled" },
    { 0x1700000a, L"badmemorylist" },
    { 0x1600000b, L"badmemoryaccess" },
    { 0x1500000c, L"firstmegabytepolicy" },
    { 0x1500000d, L"relocatephysical" },
    { 0x1500000e, L"avoidlowmemory" },
    { 0x1600000f, L"traditionalkseg" },
    { 0x16000010, L"bootdebug" },
    { 0x15000011, L"debugtype" },
    { 0x15000012, L"debugaddress" },
    { 0x15000013, L"debugport" },
    { 0x15000014, L"baudrate" },
    { 0x15000015, L"channel" },
    { 0x12000016, L"targetname" },
    { 0x16000017, L"noumex" },
    { 0x15000018, L"debugstart" },
    { 0x12000019, L"busparams" },
    { 0x1500001a, L"hostip" },
    { 0x1500001b, L"port" },
    { 0x1600001c, L"dhcp" },
    { 0x1200001d, L"key" },
    { 0x16000020, L"bootems" },
    { 0x15000022, L"emsport" },
    { 0x15000023, L"emsbaudrate" },
    { 0x12000030, L"loadoptions" },
    { 0x16000040, L"advancedoptions" },
    { 0x16000041, L"optionsedit" },
    { 0x15000042, L"keyringaddress" },
    { 0x16000046, L"graphicsmodedisabled" },
    { 0x15000047, L"configaccesspolicy" },
    { 0x16000048, L"nointegritychecks" },
    { 0x16000049, L"testsigning" },
    { 0x16000050, L"extendedinput" },
    { 0x15000051, L"initialconsoleinput" },
    { 0x15000052, L"graphicsresolution" },
    { 0x16000053, L"restartonfailure" },
    { 0x16000054, L"highestmode" },
    { 0x16000060, L"isolatedcontext" },
    { 0x15000065, L"displaymessage" },
    { 0x15000066, L"displaymessageoverride" },
    { ELEMENT_IN_MEMORY_SETTINGS, L"allowedinmemorysettings" },
};

static const ELEMENT_NAME BootMgrElements[] =
{
    { 0x24000001, L"displayorder" },
    { 0x24000002, L"bootsequence" },
    { 0x23000003, L"default" },
    { 0x25000004, L"timeout" },
    { 0x26000005, L"resume" },
    { 0x23000006, L"resumeobject" },
    { 0x24000010, L"toolsdisplayorder" },
    { 0x26000020, L"displaybootmenu" },
    { 0x26000021, L"noerrordisplay" },
    { 0x21000022, L"bcddevice" },
    { 0x22000023, L"bcdfilepath" },
};

static const ELEMENT_NAME OsLoaderElements[] =
{
    { 0x21000001, L"osdevice" },
    { 0x22000002, L"systemroot" },
    { 0x23000003, L"resumeobject" },
    { 0x26000010, L"detecthal" },
    { 0x22000011, L"kernel" },
    { 0x22000012, L"hal" },
    { 0x22000013, L"dbgtransport" },
    { 0x25000020, L"nx" },
    { 0x25000021, L"pae" },
    { 0x26000022, L"winpe" },
    { 0x26000024, L"nocrashautoreboot" },
    { 0x26000025, L"lastknowngood" },
    { 0x26000030, L"nolowmem" },
    { 0x25000031, L"removememory" },
    { 0x25000032, L"increaseuserva" },
    { 0x26000040, L"vga" },
    { 0x26000041, L"quietboot" },
    { 0x26000042, L"novesa" },
    { 0x25000050, L"clustermodeaddressing" },
    { 0x26000051, L"usephysicaldestination" },
    { 0x25000052, L"restrictapiccluster" },
    { 0x26000060, L"onecpu" },
    { 0x25000061, L"numproc" },
    { 0x26000062, L"maxproc" },
    { 0x25000063, L"configflags" },
    { 0x26000064, L"maxgroup" },
    { 0x26000065, L"groupaware" },
    { 0x25000066, L"groupsize" },
    { 0x26000070, L"usefirmwarepcisettings" },
    { 0x25000071, L"msi" },
    { 0x25000072, L"pciexpress" },
    { 0x25000080, L"safeboot" },
    { 0x26000081, L"safebootalternateshell" },
    { 0x26000090, L"bootlog" },
    { 0x26000091, L"sos" },
    { 0x260000a0, L"debug" },
    { 0x260000a1, L"halbreakpoint" },
    { 0x260000a2, L"useplatformclock" },
    { 0x260000a3, L"forcelegacyplatform" },
    { 0x260000a4, L"useplatformtick" },
    { 0x260000a5, L"disabledynamictick" },
    { 0x250000a6, L"tscsyncpolicy" },
    { 0x260000b0, L"ems" },
    { 0x250000c0, L"forcefailure" },
    { 0x250000c1, L"driverloadfailurepolicy" },
    { 0x250000c2, L"bootmenupolicy" },
    { 0x260000c3, L"onetimeadvancedoptions" },
    { 0x260000c4, L"onetimeoptionsedit" },
    { 0x250000e0, L"bootstatuspolicy" },
    { 0x260000e1, L"disableelamdrivers" },
    { 0x250000f0, L"hypervisorlaunchtype" },
    { 0x220000f1, L"hypervisorpath" },
    { 0x260000f2, L"hypervisordebug" },
    { 0x250000f3, L"hypervisordebugtype" },
    { 0x250000f4, L"hypervisordebugport" },
    { 0x250000f5, L"hypervisorbaudrate" },
    { 0x250000f6, L"hypervisorchannel" },
    { 0x260000f8, L"hypervisordisableslat" },
    { 0x220000f9, L"hypervisorbusparams" },
    { 0x250000fa, L"hypervisornumproc" },
    { 0x250000fb, L"hypervisorrootprocpernode" },
    { 0x260000fc, L"hypervisoruselargevtlb" },
    { 0x250000fd, L"hypervisorhostip" },
    { 0x250000fe, L"hypervisorhostport" },
    { 0x250000ff, L"hypervisordebugpages" },
};

static const ELEMENT_NAME DeviceElements[] =
{
    { 0x35000001, L"ramdiskimageoffset" },
    { 0x35000002, L"ramdisktftpclientport" },
    { 0x31000003, L"ramdisksdidevice" },
    { 0x32000004, L"ramdisksdipath" },
    { 0x35000005, L"ramdiskimagelength" },
    { 0x36000006, L"exportascd" },
    { 0x35000007, L"ramdisktftpblocksize" },
    { 0x35000008, L"ramdisktftpwindowsize" },
    { 0x36000009, L"ramdiskmcenabled" },
    { 0x3600000a, L"ramdiskmctftpfallback" },
    { 0x3600000b, L"ramdisktftpvarwindow" },
};

static const VALUE_NAME ValueNames[] =
{
    { 0x15000011, 0, L"Serial" },
    { 0x15000011, 1, L"1394" },
    { 0x15000011, 2, L"USB" },
    { 0x15000011, 3, L"NET" },
    { 0x25000020, 0, L"OptIn" },
    { 0x25000020, 1, L"OptOut" },
    { 0x25000020, 2, L"AlwaysOff" },
    { 0x25000020, 3, L"AlwaysOn" },
    { 0x250000c2, 0, L"Legacy" },
    { 0x250000c2, 1, L"Standard" },
    { 0x250000f3, 0, L"Serial" },
    { 0x250000f3, 1, L"1394" },
    { 0x250000f3, 3, L"NET" },
};

/* A store in a file: a key below HKEY_LOCAL_MACHINE when it has a name, else a hive of this process alone */
typedef struct _STORE_FILE
{
    HKEY Root;
    WCHAR Name[STORE_NAME_CHARS];
} STORE_FILE, *PSTORE_FILE;

static HKEY Store;
static STORE_FILE OpenedFile;
static HKEY Objects;
static DWORD KeyOptions;
static BOOL Verbose;
static BOOL SystemStore = TRUE;
static PCWSTR StorePath;
static WCHAR CurrentId[ID_CHARS];
static WCHAR DefaultId[ID_CHARS];
static BCDDEV_PARTITION LetterVolumes[26];
static BOOL LetterValid[26];
static BOOL LettersScanned;
static BOOL Modified;

static VOID
PrintSystemMessage(
    _In_ DWORD Error)
{
    PWSTR Text = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, Error, 0, (PWSTR)&Text, 0, NULL) && Text)
    {
        ConPuts(StdErr, Text);
        LocalFree(Text);
        return;
    }
    ConPrintf(StdErr, L"0x%08lx\n", Error);
}

static int
Fail(
    _In_ PCWSTR Text,
    _In_ DWORD Error)
{
    ConPuts(StdErr, Text);
    if (Error != ERROR_SUCCESS)
        PrintSystemMessage(Error);
    return 1;
}

static int
Succeed(VOID)
{
    ConPuts(StdOut, L"The operation completed successfully.\n");
    return 0;
}

static BOOL
IsSwitch(
    _In_ PCWSTR Arg,
    _In_ PCWSTR Name)
{
    return (Arg[0] == L'/' || Arg[0] == L'-') && _wcsicmp(Arg + 1, Name) == 0;
}

static BOOL
IsOption(
    _In_ PCWSTR Arg)
{
    return Arg[0] == L'/' || (Arg[0] == L'-' && iswalpha(Arg[1]));
}

static BOOL
ParseGuid(
    _In_ PCWSTR Text,
    _Out_writes_(ID_CHARS) PWSTR Id)
{
    static const UINT Dashes[] = { 9, 14, 19, 24 };
    UINT i, d = 0;

    if (wcslen(Text) != ID_CHARS - 1 || Text[0] != L'{' || Text[ID_CHARS - 2] != L'}')
        return FALSE;
    for (i = 1; i < ID_CHARS - 2; i++)
    {
        if (d < ARRAYSIZE(Dashes) && i == Dashes[d])
        {
            if (Text[i] != L'-')
                return FALSE;
            d++;
            continue;
        }
        if (!iswxdigit(Text[i]))
            return FALSE;
    }
    for (i = 0; i < ID_CHARS - 1; i++)
        Id[i] = towlower(Text[i]);
    Id[ID_CHARS - 1] = UNICODE_NULL;
    return TRUE;
}

static BOOL
GuidToId(
    _In_ const GUID* Guid,
    _Out_writes_(ID_CHARS) PWSTR Id)
{
    return SUCCEEDED(StringCchPrintfW(Id, ID_CHARS, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
                                      Guid->Data1, Guid->Data2, Guid->Data3, Guid->Data4[0], Guid->Data4[1],
                                      Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5],
                                      Guid->Data4[6], Guid->Data4[7]));
}

static BOOL
IdToGuid(
    _In_ PCWSTR Id,
    _Out_ GUID* Guid)
{
    WCHAR Part[9];
    UINT i;

    ZeroMemory(Guid, sizeof(*Guid));
    if (wcslen(Id) != ID_CHARS - 1)
        return FALSE;
    StringCchCopyNW(Part, ARRAYSIZE(Part), Id + 1, 8);
    Guid->Data1 = wcstoul(Part, NULL, 16);
    StringCchCopyNW(Part, ARRAYSIZE(Part), Id + 10, 4);
    Guid->Data2 = (USHORT)wcstoul(Part, NULL, 16);
    StringCchCopyNW(Part, ARRAYSIZE(Part), Id + 15, 4);
    Guid->Data3 = (USHORT)wcstoul(Part, NULL, 16);
    for (i = 0; i < 8; i++)
    {
        StringCchCopyNW(Part, ARRAYSIZE(Part), Id + (i < 2 ? 20 + 2 * i : 25 + 2 * (i - 2)), 2);
        Guid->Data4[i] = (UCHAR)wcstoul(Part, NULL, 16);
    }
    return TRUE;
}

static const WELL_KNOWN*
FindWellKnownId(
    _In_ PCWSTR Id)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(WellKnown); i++)
    {
        if (_wcsicmp(WellKnown[i].Id, Id) == 0)
            return &WellKnown[i];
    }
    return NULL;
}

static const WELL_KNOWN*
FindWellKnownAlias(
    _In_ PCWSTR Alias)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(WellKnown); i++)
    {
        if (_wcsicmp(WellKnown[i].Alias, Alias) == 0)
            return &WellKnown[i];
    }
    return NULL;
}

static LONG
OpenKey(
    _In_ HKEY Root,
    _In_ PCWSTR Path,
    _In_ REGSAM Access,
    _Out_ PHKEY Key)
{
    return RegOpenKeyExW(Root, Path, KeyOptions, Access, Key);
}

static LONG
CreateKey(
    _In_ HKEY Root,
    _In_ PCWSTR Path,
    _Out_ PHKEY Key)
{
    return RegCreateKeyExW(Root, Path, 0, NULL, KeyOptions, KEY_ALL_ACCESS, NULL, Key, NULL);
}

static BOOL
ObjectExists(
    _In_ PCWSTR Id)
{
    HKEY Key;

    if (OpenKey(Objects, Id, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static BOOL
ReadObjectType(
    _In_ PCWSTR Id,
    _Out_ PULONG Type)
{
    WCHAR Path[ID_CHARS + 16];
    DWORD Size = sizeof(*Type), ValueType;
    HKEY Key;
    LONG Error;

    *Type = 0;
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Description", Id)) ||
        OpenKey(Objects, Path, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Error = RegQueryValueExW(Key, L"Type", NULL, &ValueType, (PBYTE)Type, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && ValueType == REG_DWORD;
}

static LONG
ReadElement(
    _In_ PCWSTR Id,
    _In_ ULONG Element,
    _Out_ PDWORD Type,
    _Out_writes_bytes_(*Size) PVOID Data,
    _Inout_ PDWORD Size)
{
    WCHAR Path[ID_CHARS + 24];
    HKEY Key;
    LONG Error;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements\\%08lx", Id, Element)))
        return ERROR_BUFFER_OVERFLOW;
    Error = OpenKey(Objects, Path, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegQueryValueExW(Key, L"Element", NULL, Type, Data, Size);
    RegCloseKey(Key);
    return Error;
}

static LONG
WriteElement(
    _In_ PCWSTR Id,
    _In_ ULONG Element,
    _In_ DWORD Type,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ DWORD Size)
{
    WCHAR Path[ID_CHARS + 24];
    HKEY Key;
    LONG Error;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements\\%08lx", Id, Element)))
        return ERROR_BUFFER_OVERFLOW;
    Error = CreateKey(Objects, Path, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, L"Element", 0, Type, Data, Size);
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS)
        Modified = TRUE;
    return Error;
}

static LONG
DeleteKeyTree(
    _In_ HKEY Root,
    _In_ PCWSTR Path)
{
    WCHAR Name[NAME_CHARS];
    DWORD Chars;
    HKEY Key;
    LONG Error;

    Error = OpenKey(Root, Path, KEY_ALL_ACCESS, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (;;)
    {
        Chars = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, 0, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Error = DeleteKeyTree(Key, Name);
        if (Error != ERROR_SUCCESS)
            break;
    }
    if (Error == ERROR_SUCCESS)
        Error = RtlNtStatusToDosError(NtDeleteKey(Key));
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS)
        Modified = TRUE;
    return Error;
}

static LONG
DeleteElement(
    _In_ PCWSTR Id,
    _In_ ULONG Element)
{
    WCHAR Path[ID_CHARS + 24];

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements\\%08lx", Id, Element)))
        return ERROR_BUFFER_OVERFLOW;
    return DeleteKeyTree(Objects, Path);
}

static LONG
CopyKeyTree(
    _In_ HKEY Source,
    _In_ HKEY Target)
{
    WCHAR Name[NAME_CHARS];
    BYTE Data[BCDDEV_ELEMENT_MAX * 4];
    DWORD Index, Chars, Size, Type;
    HKEY From, To;
    LONG Error = ERROR_SUCCESS;

    for (Index = 0; Error == ERROR_SUCCESS; Index++)
    {
        Chars = ARRAYSIZE(Name);
        Size = sizeof(Data);
        if (RegEnumValueW(Source, Index, Name, &Chars, NULL, &Type, Data, &Size) != ERROR_SUCCESS)
            break;
        Error = RegSetValueExW(Target, Name, 0, Type, Data, Size);
    }
    for (Index = 0; Error == ERROR_SUCCESS; Index++)
    {
        Chars = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Source, Index, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Error = OpenKey(Source, Name, KEY_READ, &From);
        if (Error != ERROR_SUCCESS)
            break;
        Error = CreateKey(Target, Name, &To);
        if (Error == ERROR_SUCCESS)
        {
            Error = CopyKeyTree(From, To);
            RegCloseKey(To);
        }
        RegCloseKey(From);
    }
    return Error;
}

static const ELEMENT_NAME*
ElementTable(
    _In_ ULONG ObjectType,
    _In_ ULONG Element,
    _Out_ PUINT Count)
{
    ULONG Application = OBJECT_APPLICATION(ObjectType);

    *Count = 0;
    switch (ELEMENT_CLASS(Element))
    {
        case CLASS_LIBRARY:
            *Count = ARRAYSIZE(LibraryElements);
            return LibraryElements;
        case CLASS_DEVICE:
            *Count = ARRAYSIZE(DeviceElements);
            return DeviceElements;
        case CLASS_APPLICATION:
            if (OBJECT_CLASS(ObjectType) != CLASS_OBJECT_APP && OBJECT_CLASS(ObjectType) != CLASS_OBJECT_INHERIT)
                return NULL;
            if (Application == APP_FWBOOTMGR || Application == APP_BOOTMGR)
            {
                *Count = ARRAYSIZE(BootMgrElements);
                return BootMgrElements;
            }
            if (Application == APP_OSLOADER)
            {
                *Count = ARRAYSIZE(OsLoaderElements);
                return OsLoaderElements;
            }
            return NULL;
    }
    return NULL;
}

static BOOL
ElementName(
    _In_ ULONG ObjectType,
    _In_ ULONG Element,
    _Out_writes_(NAME_CHARS) PWSTR Name)
{
    const ELEMENT_NAME* Table;
    UINT Count, i;

    Table = ElementTable(ObjectType, Element, &Count);
    for (i = 0; Table && i < Count; i++)
    {
        if (Table[i].Id == Element)
        {
            StringCchCopyW(Name, NAME_CHARS, Table[i].Name);
            return TRUE;
        }
    }
    StringCchPrintfW(Name, NAME_CHARS, L"custom:%08lx", Element);
    return FALSE;
}

static BOOL
LookupElement(
    _In_ ULONG ObjectType,
    _In_ PCWSTR Name,
    _Out_ PULONG Element)
{
    static const ULONG Classes[] = { CLASS_LIBRARY << 28, CLASS_APPLICATION << 28, CLASS_DEVICE << 28 };
    const ELEMENT_NAME* Table;
    PWSTR End;
    UINT Count, c, i;

    if (_wcsnicmp(Name, L"custom:", 7) == 0)
    {
        *Element = wcstoul(Name + 7, &End, 16);
        return Name[7] != UNICODE_NULL && *End == UNICODE_NULL && ELEMENT_FORMAT(*Element) != 0;
    }
    for (c = 0; c < ARRAYSIZE(Classes); c++)
    {
        Table = ElementTable(ObjectType, Classes[c], &Count);
        for (i = 0; Table && i < Count; i++)
        {
            if (_wcsicmp(Table[i].Name, Name) == 0)
            {
                *Element = Table[i].Id;
                return TRUE;
            }
        }
    }
    return FALSE;
}

static BOOL
ReadBootManagerDefault(
    _Out_writes_(ID_CHARS) PWSTR Id)
{
    WCHAR Value[ID_CHARS + 1];
    DWORD Size = sizeof(Value) - sizeof(WCHAR), Type;

    ZeroMemory(Value, sizeof(Value));
    return ReadElement(BOOTMGR_ID, ELEMENT_DEFAULT, &Type, Value, &Size) == ERROR_SUCCESS && Type == REG_SZ &&
           ParseGuid(Value, Id);
}

static VOID
ReadCurrentId(VOID)
{
    SYSTEM_BOOT_ENVIRONMENT_INFORMATION Info;
    static const GUID Zero;

    CurrentId[0] = UNICODE_NULL;
    if (!SystemStore ||
        !NT_SUCCESS(NtQuerySystemInformation(SystemBootEnvironmentInformation, &Info, sizeof(Info), NULL)) ||
        IsEqualGUID(&Info.BootIdentifier, &Zero))
    {
        return;
    }
    GuidToId(&Info.BootIdentifier, CurrentId);
}

static DWORD
ResolveId(
    _In_ PCWSTR Text,
    _Out_writes_(ID_CHARS) PWSTR Id)
{
    const WELL_KNOWN* Known;

    if (ParseGuid(Text, Id))
        return ERROR_SUCCESS;
    Known = FindWellKnownAlias(Text);
    if (Known)
    {
        StringCchCopyW(Id, ID_CHARS, Known->Id);
        return ERROR_SUCCESS;
    }
    if (_wcsicmp(Text, L"{default}") == 0)
    {
        if (!ReadBootManagerDefault(Id))
            return ERROR_FILE_NOT_FOUND;
        return ERROR_SUCCESS;
    }
    if (_wcsicmp(Text, L"{current}") == 0)
    {
        if (!CurrentId[0])
            return ERROR_INVALID_PARAMETER;
        StringCchCopyW(Id, ID_CHARS, CurrentId);
        return ERROR_SUCCESS;
    }
    return ERROR_INVALID_PARAMETER;
}

static VOID
DisplayId(
    _In_ PCWSTR Id,
    _Out_writes_(ID_CHARS) PWSTR Text)
{
    const WELL_KNOWN* Known;

    StringCchCopyW(Text, ID_CHARS, Id);
    if (Verbose)
        return;
    if (CurrentId[0] && _wcsicmp(Id, CurrentId) == 0 && ObjectExists(Id))
    {
        StringCchCopyW(Text, ID_CHARS, L"{current}");
        return;
    }
    if (DefaultId[0] && _wcsicmp(Id, DefaultId) == 0 && ObjectExists(Id))
    {
        StringCchCopyW(Text, ID_CHARS, L"{default}");
        return;
    }
    Known = FindWellKnownId(Id);
    if (Known)
        StringCchCopyW(Text, ID_CHARS, Known->Alias);
}

static VOID
DisplayVolume(
    _In_ const BCDDEV_PARTITION* Partition,
    _Out_writes_(Chars) PWSTR Text,
    _In_ UINT Chars)
{
    WCHAR Volume[MAX_PATH], Paths[MAX_PATH], Device[MAX_PATH];
    BCDDEV_PARTITION Found;
    DWORD Drives, Length;
    SIZE_T NameLength;
    HANDLE Find;
    UINT i;

    if (!LettersScanned)
    {
        LettersScanned = TRUE;
        Drives = GetLogicalDrives();
        for (i = 0; i < ARRAYSIZE(LetterVolumes); i++)
        {
            WCHAR Path[] = L"\\\\.\\A:";

            Path[4] = (WCHAR)(L'A' + i);
            LetterValid[i] = (Drives & (1u << i)) && BcdDevQueryVolume(Path, &LetterVolumes[i]) == ERROR_SUCCESS;
        }
    }
    for (i = 0; i < ARRAYSIZE(LetterVolumes); i++)
    {
        if (LetterValid[i] && BcdDevSamePartition(&LetterVolumes[i], Partition))
        {
            StringCchPrintfW(Text, Chars, L"%c:", (WCHAR)(L'A' + i));
            return;
        }
    }

    StringCchCopyW(Text, Chars, L"unknown");
    Find = FindFirstVolumeW(Volume, ARRAYSIZE(Volume));
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        NameLength = wcslen(Volume);
        if (NameLength < 5 || Volume[NameLength - 1] != L'\\')
            continue;
        Volume[NameLength - 1] = UNICODE_NULL;
        if (BcdDevQueryVolume(Volume, &Found) != ERROR_SUCCESS || !BcdDevSamePartition(&Found, Partition))
            continue;
        Volume[NameLength - 1] = L'\\';
        if (GetVolumePathNamesForVolumeNameW(Volume, Paths, ARRAYSIZE(Paths), &Length) && Paths[0] &&
            Paths[1] == L':')
        {
            StringCchPrintfW(Text, Chars, L"%c:", Paths[0]);
            break;
        }
        Volume[NameLength - 1] = UNICODE_NULL;
        if (QueryDosDeviceW(Volume + 4, Device, ARRAYSIZE(Device)))
            StringCchCopyW(Text, Chars, Device);
        break;
    } while (FindNextVolumeW(Find, Volume, ARRAYSIZE(Volume)));
    FindVolumeClose(Find);
}

static VOID
DisplayDevice(
    _In_reads_bytes_(Size) const BYTE* Element,
    _In_ DWORD Size,
    _Out_writes_(Chars) PWSTR Text,
    _In_ UINT Chars)
{
    WCHAR Parent[MAX_PATH], Options[ID_CHARS], OptionsId[ID_CHARS];
    BCDDEV_INFO Info;
    static const GUID Zero;

    if (!BcdDevParse(Element, Size, &Info))
    {
        StringCchCopyW(Text, Chars, L"unknown");
        return;
    }
    switch (Info.Kind)
    {
        case BcdDevBoot:
            StringCchCopyW(Text, Chars, L"boot");
            return;

        case BcdDevPartition:
            StringCchCopyW(Text, Chars, L"partition=");
            DisplayVolume(&Info.Partition, Parent, ARRAYSIZE(Parent));
            if (_wcsicmp(Parent, L"unknown") == 0)
                StringCchCopyW(Text, Chars, Parent);
            else
                StringCchCatW(Text, Chars, Parent);
            return;

        case BcdDevRamdisk:
            if (Info.ParentKind == BcdDevBoot)
                StringCchCopyW(Parent, ARRAYSIZE(Parent), L"boot");
            else
                DisplayVolume(&Info.Partition, Parent, ARRAYSIZE(Parent));
            StringCchPrintfW(Text, Chars, L"ramdisk=[%s]%.*s", Parent, (int)Info.PathChars, Info.Path);
            if (!IsEqualGUID(&Info.Options, &Zero) && GuidToId(&Info.Options, OptionsId))
            {
                DisplayId(OptionsId, Options);
                StringCchCatW(Text, Chars, L",");
                StringCchCatW(Text, Chars, Options);
            }
            return;

        default:
            StringCchCopyW(Text, Chars, L"unknown");
            return;
    }
}

static VOID
PrintLine(
    _In_opt_ PCWSTR Name,
    _In_ PCWSTR Value)
{
    ConPrintf(StdOut, L"%-*s%s\n", NAME_COLUMN, Name ? Name : L"", Value);
}

static VOID
PrintNamed(
    _In_ PCWSTR Name,
    _In_ PCWSTR Value)
{
    WCHAR Column[NAME_CHARS + 2];
    SIZE_T Length = wcslen(Name);

    /* FIXME: the spacing Windows uses after a name of 24 characters or more is unverified */
    StringCchPrintfW(Column, ARRAYSIZE(Column), L"%-*s", NAME_COLUMN, Name);
    if (Length >= NAME_COLUMN)
        StringCchCatW(Column, ARRAYSIZE(Column), L" ");
    ConPrintf(StdOut, L"%s%s\n", Column, Value);
}

static VOID
PrintElement(
    _In_ ULONG ObjectType,
    _In_ ULONG Element,
    _In_ DWORD Type,
    _In_reads_bytes_(Size) const BYTE* Data,
    _In_ DWORD Size)
{
    WCHAR Name[NAME_CHARS], Value[VALUE_CHARS], Id[ID_CHARS], Shown[ID_CHARS];
    PCWSTR Item, End = (PCWSTR)(Data + (Size & ~1u));
    ULONGLONG Number = 0;
    BOOL First = TRUE, Known;
    UINT i;

    Known = ElementName(ObjectType, Element, Name);
    switch (ELEMENT_FORMAT(Element))
    {
        case FORMAT_DEVICE:
            DisplayDevice(Data, Size, Value, ARRAYSIZE(Value));
            PrintNamed(Name, Value);
            return;

        case FORMAT_OBJECT:
            StringCchCopyNW(Value, ARRAYSIZE(Value), (PCWSTR)Data, Size / sizeof(WCHAR));
            if (ParseGuid(Value, Id))
                DisplayId(Id, Value);
            PrintNamed(Name, Value);
            return;

        case FORMAT_OBJECT_LIST:
            for (Item = (PCWSTR)Data; Item < End && *Item; Item += wcslen(Item) + 1)
            {
                StringCchCopyNW(Value, ARRAYSIZE(Value), Item, End - Item);
                if (ParseGuid(Value, Id))
                {
                    DisplayId(Id, Shown);
                    StringCchCopyW(Value, ARRAYSIZE(Value), Shown);
                }
                if (First)
                    PrintNamed(Name, Value);
                else
                    PrintLine(NULL, Value);
                First = FALSE;
            }
            return;

        case FORMAT_INTEGER:
        case FORMAT_BOOLEAN:
            CopyMemory(&Number, Data, min(Size, sizeof(Number)));
            if (ELEMENT_FORMAT(Element) == FORMAT_BOOLEAN)
            {
                PrintNamed(Name, (Number & 0xFF) ? L"Yes" : L"No");
                return;
            }
            for (i = 0; i < ARRAYSIZE(ValueNames); i++)
            {
                if (Known && ValueNames[i].Element == Element && ValueNames[i].Value == Number)
                {
                    PrintNamed(Name, ValueNames[i].Name);
                    return;
                }
            }
            StringCchPrintfW(Value, ARRAYSIZE(Value), L"%I64u", Number);
            PrintNamed(Name, Value);
            return;

        case FORMAT_INTEGER_LIST:
            for (i = 0; i + sizeof(ULONGLONG) <= Size; i += sizeof(ULONGLONG))
            {
                CopyMemory(&Number, Data + i, sizeof(Number));
                StringCchPrintfW(Value, ARRAYSIZE(Value), Element == ELEMENT_IN_MEMORY_SETTINGS ? L"0x%I64x" : L"%I64u",
                                 Number);
                if (First)
                    PrintNamed(Name, Value);
                else
                    PrintLine(NULL, Value);
                First = FALSE;
            }
            return;

        default:
            if (Type == REG_SZ)
            {
                StringCchCopyNW(Value, ARRAYSIZE(Value), (PCWSTR)Data, Size / sizeof(WCHAR));
                PrintNamed(Name, Value);
            }
            return;
    }
}

static int __cdecl
CompareElements(
    _In_ const void* First,
    _In_ const void* Second)
{
    ULONG A = *(const ULONG*)First, B = *(const ULONG*)Second;

    return A < B ? -1 : A > B;
}

static int __cdecl
CompareObjects(
    _In_ const void* First,
    _In_ const void* Second)
{
    const OBJECT_ENTRY* A = First;
    const OBJECT_ENTRY* B = Second;

    if (A->Type != B->Type)
        return A->Type < B->Type ? -1 : 1;
    return _wcsicmp(A->Id, B->Id);
}

static VOID
ObjectTitle(
    _In_ PCWSTR Id,
    _In_ ULONG Type,
    _Out_writes_(Chars) PWSTR Title,
    _In_ UINT Chars)
{
    const WELL_KNOWN* Known = FindWellKnownId(Id);
    UINT i;

    if (Known && Known->Title && Known->Type == Type)
    {
        StringCchCopyW(Title, Chars, Known->Title);
        return;
    }
    for (i = 0; i < ARRAYSIZE(TypeTitles); i++)
    {
        if (TypeTitles[i].Type == Type)
        {
            StringCchCopyW(Title, Chars, TypeTitles[i].Name);
            return;
        }
    }
    if (OBJECT_CLASS(Type) == CLASS_OBJECT_APP && OBJECT_IMAGE(Type) == 4)
    {
        StringCchPrintfW(Title, Chars, L"Real-mode Application (%08lx)", Type);
        return;
    }
    /* FIXME: the titles Windows gives other object types are unverified */
    StringCchPrintfW(Title, Chars, L"Object (%08lx)", Type);
}

static VOID
PrintObject(
    _In_ PCWSTR Id,
    _In_ ULONG Type)
{
    WCHAR Path[ID_CHARS + 16], Name[NAME_CHARS], Title[NAME_CHARS * 2], Dashes[NAME_CHARS * 2], Shown[ID_CHARS];
    ULONG Elements[ELEMENTS_MAX];
    PBYTE Data;
    DWORD Index, Chars, Count = 0, Size, ValueType;
    SIZE_T Length, i;
    HKEY Key;
    PWSTR End;

    ObjectTitle(Id, Type, Title, ARRAYSIZE(Title));
    Length = min(wcslen(Title), ARRAYSIZE(Dashes) - 1);
    for (i = 0; i < Length; i++)
        Dashes[i] = L'-';
    Dashes[Length] = UNICODE_NULL;
    ConPrintf(StdOut, L"\n%s\n%s\n", Title, Dashes);
    DisplayId(Id, Shown);
    PrintNamed(L"identifier", Shown);

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements", Id)) ||
        OpenKey(Objects, Path, KEY_READ, &Key) != ERROR_SUCCESS)
    {
        return;
    }
    for (Index = 0; Count < ARRAYSIZE(Elements); Index++)
    {
        Chars = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, Index, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Elements[Count] = wcstoul(Name, &End, 16);
        if (Chars == 8 && *End == UNICODE_NULL)
            Count++;
    }
    RegCloseKey(Key);
    qsort(Elements, Count, sizeof(Elements[0]), CompareElements);

    Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, BCDDEV_ELEMENT_MAX * 8 + sizeof(WCHAR) * 2);
    if (!Data)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        Size = BCDDEV_ELEMENT_MAX * 8;
        ZeroMemory(Data, Size + sizeof(WCHAR) * 2);
        if (ReadElement(Id, Elements[Index], &ValueType, Data, &Size) == ERROR_SUCCESS)
            PrintElement(Type, Elements[Index], ValueType, Data, Size);
    }
    HeapFree(GetProcessHeap(), 0, Data);
}

static UINT
ListObjects(
    _Out_writes_(OBJECTS_MAX) POBJECT_ENTRY List)
{
    WCHAR Name[NAME_CHARS];
    DWORD Index, Chars;
    UINT Count = 0;

    for (Index = 0; Count < OBJECTS_MAX; Index++)
    {
        Chars = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Objects, Index, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (!ParseGuid(Name, List[Count].Id) || !ReadObjectType(Name, &List[Count].Type))
            continue;
        StringCchCopyW(List[Count].Id, ID_CHARS, Name);
        Count++;
    }
    qsort(List, Count, sizeof(List[0]), CompareObjects);
    return Count;
}

static BOOL
MatchesFilter(
    _In_ PCWSTR Filter,
    _In_ ULONG Type)
{
    if (_wcsicmp(Filter, L"all") == 0)
        return TRUE;
    if (_wcsicmp(Filter, L"firmware") == 0)
        return OBJECT_CLASS(Type) == CLASS_OBJECT_APP && OBJECT_IMAGE(Type) == IMAGE_FIRMWARE;
    if (_wcsicmp(Filter, L"bootapp") == 0)
        return OBJECT_CLASS(Type) == CLASS_OBJECT_APP && OBJECT_IMAGE(Type) == IMAGE_BOOT_APP;
    if (_wcsicmp(Filter, L"bootmgr") == 0)
        return Type == TYPE_BOOTMGR;
    if (_wcsicmp(Filter, L"osloader") == 0)
        return Type == TYPE_OSLOADER;
    if (_wcsicmp(Filter, L"resume") == 0)
        return Type == TYPE_RESUME;
    if (_wcsicmp(Filter, L"memdiag") == 0)
        return Type == TYPE_MEMDIAG;
    if (_wcsicmp(Filter, L"inherit") == 0)
        return OBJECT_CLASS(Type) == CLASS_OBJECT_INHERIT;
    return FALSE;
}

static BOOL
IsFilter(
    _In_ PCWSTR Filter)
{
    static const PCWSTR Filters[] =
    {
        L"active", L"all", L"firmware", L"bootapp", L"bootmgr", L"osloader", L"resume", L"memdiag", L"inherit"
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Filters); i++)
    {
        if (_wcsicmp(Filters[i], Filter) == 0)
            return TRUE;
    }
    return FALSE;
}

static UINT
PrintActive(VOID)
{
    WCHAR Order[LIST_MAX * ID_CHARS + 2], Id[ID_CHARS];
    DWORD Size = sizeof(Order) - 2 * sizeof(WCHAR), Type;
    PCWSTR Item;
    ULONG ObjectType;
    UINT Printed = 0;

    if (!ReadObjectType(BOOTMGR_ID, &ObjectType))
        return 0;
    PrintObject(BOOTMGR_ID, ObjectType);
    Printed++;

    ZeroMemory(Order, sizeof(Order));
    if (ReadElement(BOOTMGR_ID, ELEMENT_DISPLAY_ORDER, &Type, Order, &Size) != ERROR_SUCCESS || Type != REG_MULTI_SZ)
        return Printed;
    for (Item = Order; *Item; Item += wcslen(Item) + 1)
    {
        if (ParseGuid(Item, Id) && ReadObjectType(Id, &ObjectType))
        {
            PrintObject(Id, ObjectType);
            Printed++;
        }
    }
    return Printed;
}

static int
EnumCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    POBJECT_ENTRY List;
    WCHAR Id[ID_CHARS];
    PCWSTR Filter = Argc > 0 ? Argv[0] : L"active";
    DWORD Error;
    ULONG Type;
    UINT Count, Printed = 0, i;

    if (Filter[0] == L'{')
    {
        Error = ResolveId(Filter, Id);
        if (Error == ERROR_INVALID_PARAMETER)
            return Fail(L"The specified entry type is invalid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
        if (Error == ERROR_SUCCESS && ReadObjectType(Id, &Type))
        {
            PrintObject(Id, Type);
            Printed++;
        }
    }
    else if (!IsFilter(Filter))
    {
        return Fail(L"The specified entry type is invalid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    }
    else if (_wcsicmp(Filter, L"active") == 0)
    {
        Printed = PrintActive();
    }
    else
    {
        List = HeapAlloc(GetProcessHeap(), 0, OBJECTS_MAX * sizeof(*List));
        if (!List)
            return Fail(L"", ERROR_NOT_ENOUGH_MEMORY);
        Count = ListObjects(List);
        for (i = 0; i < Count; i++)
        {
            if (MatchesFilter(Filter, List[i].Type))
            {
                PrintObject(List[i].Id, List[i].Type);
                Printed++;
            }
        }
        HeapFree(GetProcessHeap(), 0, List);
    }

    if (Printed == 0)
        ConPuts(StdOut, L"There are no matching objects or the store is empty.\n");
    return 0;
}

static DWORD
ParentElement(
    _In_ PCWSTR Volume,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size)
{
    WCHAR Path[MAX_PATH];
    BCDDEV_PARTITION Partition;

    if (_wcsicmp(Volume, L"boot") == 0)
        return BcdDevBuildBoot(Element, Size);
    if (wcslen(Volume) == 2 && iswalpha(Volume[0]) && Volume[1] == L':')
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\%c:", Volume[0]);
    }
    else if (Volume[0] == L'\\')
    {
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\?\\GLOBALROOT%s", Volume)))
            return ERROR_GEN_FAILURE;
    }
    else
    {
        return ERROR_GEN_FAILURE;
    }
    if (BcdDevQueryVolume(Path, &Partition) != ERROR_SUCCESS)
        return ERROR_GEN_FAILURE;
    return BcdDevBuildPartition(&Partition, Element, Size);
}

static DWORD
ParseDeviceValue(
    _In_ PCWSTR Value,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size)
{
    WCHAR Volume[MAX_PATH], Path[MAX_PATH], OptionsId[ID_CHARS];
    BYTE Parent[BCDDEV_PARTITION_SIZE];
    DWORD ParentSize = sizeof(Parent), Error;
    PCWSTR Close, Comma;
    GUID Options;

    if (_wcsicmp(Value, L"boot") == 0)
        return BcdDevBuildBoot(Element, Size);
    if (_wcsnicmp(Value, L"partition=", 10) == 0)
        return Value[10] ? ParentElement(Value + 10, Element, Size) : ERROR_INVALID_PARAMETER;
    if (_wcsnicmp(Value, L"ramdisk=[", 9) != 0)
        return ERROR_INVALID_PARAMETER;

    Close = wcschr(Value + 9, L']');
    if (!Close || Close == Value + 9 || FAILED(StringCchCopyNW(Volume, ARRAYSIZE(Volume), Value + 9, Close - Value - 9)))
        return ERROR_INVALID_PARAMETER;
    Comma = wcsrchr(Close, L',');
    if (Comma && Comma[1] != L'{')
        Comma = NULL;
    if (Comma)
    {
        Error = ResolveId(Comma + 1, OptionsId);
        if (Error != ERROR_SUCCESS || !IdToGuid(OptionsId, &Options))
            return ERROR_INVALID_PARAMETER;
    }
    if (FAILED(StringCchCopyNW(Path, ARRAYSIZE(Path), Close + 1, Comma ? (SIZE_T)(Comma - Close - 1) : wcslen(Close + 1))) ||
        !Path[0])
    {
        return ERROR_INVALID_PARAMETER;
    }
    Error = ParentElement(Volume, Parent, &ParentSize);
    if (Error != ERROR_SUCCESS)
        return Error;
    return BcdDevBuildRamdisk(Comma ? &Options : NULL, Parent, ParentSize, Path, Element, Size);
}

static BOOL
ParseInteger(
    _In_ PCWSTR Text,
    _Out_ PULONGLONG Value)
{
    PWSTR End;

    if (!Text[0] || Text[0] == L'-')
        return FALSE;
    *Value = _wcstoui64(Text, &End, (Text[0] == L'0' && (Text[1] == L'x' || Text[1] == L'X')) ? 16 : 10);
    return *End == UNICODE_NULL;
}

static BOOL
ParseBoolean(
    _In_ PCWSTR Text,
    _Out_ PBYTE Value)
{
    static const PCWSTR True[] = { L"yes", L"on", L"true", L"1" };
    static const PCWSTR False[] = { L"no", L"off", L"false", L"0" };
    UINT i;

    for (i = 0; i < ARRAYSIZE(True); i++)
    {
        if (_wcsicmp(Text, True[i]) == 0)
        {
            *Value = 1;
            return TRUE;
        }
        if (_wcsicmp(Text, False[i]) == 0)
        {
            *Value = 0;
            return TRUE;
        }
    }
    return FALSE;
}

static DWORD
BuildIdList(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv,
    _Out_writes_(Chars) PWSTR List,
    _In_ UINT Chars,
    _Out_ PDWORD Bytes)
{
    WCHAR Id[ID_CHARS];
    PWSTR Out = List;
    DWORD Error;
    int i;

    for (i = 0; i < Argc; i++)
    {
        Error = ResolveId(Argv[i], Id);
        if (Error != ERROR_SUCCESS)
            return Error;
        if ((UINT)(Out - List) + ID_CHARS + 1 > Chars)
            return ERROR_BUFFER_OVERFLOW;
        StringCchCopyW(Out, ID_CHARS, Id);
        Out += ID_CHARS;
    }
    *Out++ = UNICODE_NULL;
    *Bytes = (DWORD)((Out - List) * sizeof(WCHAR));
    return ERROR_SUCCESS;
}

static int
ObjectReferenceFailure(
    _In_ DWORD Error)
{
    if (Error == ERROR_INVALID_PARAMETER)
        return Fail(L"The specified entry identifier is not valid.\n", ERROR_INVALID_PARAMETER);
    return Fail(L"An error occurred while attempting to reference the specified entry.\n", Error);
}

static DWORD
OpenObject(
    _In_ PCWSTR Text,
    _Out_writes_(ID_CHARS) PWSTR Id,
    _Out_ PULONG Type)
{
    DWORD Error = ResolveId(Text, Id);

    if (Error != ERROR_SUCCESS)
        return _wcsicmp(Text, L"{current}") == 0 ? ERROR_FILE_NOT_FOUND : Error;
    return ReadObjectType(Id, Type) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

/* The entry a command changes, which is the running system's when the command names none */
static PCWSTR
TakeEntryArgument(
    _Inout_ int* Argc,
    _Inout_ PWSTR** Argv)
{
    PCWSTR Entry = L"{current}";

    if (*Argc > 0 && (*Argv)[0][0] == L'{')
    {
        Entry = (*Argv)[0];
        --*Argc;
        ++*Argv;
    }
    return Entry;
}

static int
SetCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS], List[LIST_MAX * ID_CHARS + 1];
    BYTE Device[BCDDEV_ELEMENT_MAX], Flag;
    ULONGLONG Number;
    ULONG Type, Element;
    DWORD Error, Size = sizeof(Device);
    BOOL Named = FALSE;
    PCWSTR Object;
    UINT i;

    Object = TakeEntryArgument(&Argc, &Argv);
    if (Argc < 2)
        return Fail(L"The set command specified is not valid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    Error = OpenObject(Object, Id, &Type);
    if (Error != ERROR_SUCCESS)
        return ObjectReferenceFailure(Error);
    if (!LookupElement(Type, Argv[0], &Element))
    {
        return Fail(L"The element data type specified is not recognized, or does not apply to the\n"
                    L"specified entry.\n" RUN_HELP, ERROR_NOT_FOUND);
    }

    switch (ELEMENT_FORMAT(Element))
    {
        case FORMAT_DEVICE:
            Error = ParseDeviceValue(Argv[1], Device, &Size);
            if (Error != ERROR_SUCCESS)
                return Fail(L"The device is not valid as specified.\n" RUN_HELP, Error);
            Error = WriteElement(Id, Element, REG_BINARY, Device, Size);
            break;

        case FORMAT_STRING:
            Error = WriteElement(Id, Element, REG_SZ, Argv[1], (DWORD)((wcslen(Argv[1]) + 1) * sizeof(WCHAR)));
            break;

        case FORMAT_OBJECT:
            Error = ResolveId(Argv[1], List);
            if (Error != ERROR_SUCCESS)
                return ObjectReferenceFailure(Error);
            Error = WriteElement(Id, Element, REG_SZ, List, ID_CHARS * sizeof(WCHAR));
            break;

        case FORMAT_OBJECT_LIST:
            Error = BuildIdList(Argc - 1, Argv + 1, List, ARRAYSIZE(List), &Size);
            if (Error != ERROR_SUCCESS)
                return ObjectReferenceFailure(Error);
            Error = WriteElement(Id, Element, REG_MULTI_SZ, List, Size);
            break;

        case FORMAT_INTEGER:
            for (i = 0; i < ARRAYSIZE(ValueNames); i++)
            {
                if (ValueNames[i].Element == Element && _wcsicmp(ValueNames[i].Name, Argv[1]) == 0)
                {
                    Number = ValueNames[i].Value;
                    Named = TRUE;
                    break;
                }
            }
            if (!Named && !ParseInteger(Argv[1], &Number))
                return Fail(L"The integer data is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
            Error = WriteElement(Id, Element, REG_BINARY, &Number, sizeof(Number));
            break;

        case FORMAT_BOOLEAN:
            if (!ParseBoolean(Argv[1], &Flag))
                return Fail(L"The boolean data is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
            Error = WriteElement(Id, Element, REG_BINARY, &Flag, sizeof(Flag));
            break;

        case FORMAT_INTEGER_LIST:
            if (Argc - 1 > (int)(sizeof(Device) / sizeof(Number)))
                return Fail(L"The integer data is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
            for (i = 1; i < (UINT)Argc; i++)
            {
                if (!ParseInteger(Argv[i], &Number))
                {
                    /* FIXME: the message Windows prints for an integer list it cannot parse is unverified */
                    return Fail(L"The integer data is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
                }
                CopyMemory(Device + (i - 1) * sizeof(Number), &Number, sizeof(Number));
            }
            Error = WriteElement(Id, Element, REG_BINARY, Device, (Argc - 1) * sizeof(Number));
            break;

        default:
            return Fail(L"The set command specified is not valid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    }

    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to set the specified data element.\n", Error);
    return Succeed();
}

static int
SwitchCommand(
    _In_ ULONG Element,
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    BOOL Ems = Element == ELEMENT_EMS || Element == ELEMENT_BOOT_EMS;
    PCWSTR Object = TakeEntryArgument(&Argc, &Argv);
    WCHAR Id[ID_CHARS];
    DWORD Error;
    ULONG Type;
    BYTE Flag;

    Error = Argc == 1 && ParseBoolean(Argv[0], &Flag) ? OpenObject(Object, Id, &Type) : ERROR_INVALID_PARAMETER;
    if (Error == ERROR_INVALID_PARAMETER)
    {
        return Fail(Ems ? L"The specified EMS settings are not valid.\n" RUN_HELP :
                          L"The parameters are not valid.\n" RUN_HELP, Error);
    }
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to access the specified entry.\n", Error);
    if (ELEMENT_CLASS(Element) == CLASS_APPLICATION && Type != TYPE_OSLOADER)
        return Fail(L"This command can only modify a Windows Boot Loader entry.\n", ERROR_INVALID_PARAMETER);

    Error = WriteElement(Id, Element, REG_BINARY, &Flag, sizeof(Flag));
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to set the specified data element.\n", Error);
    return Succeed();
}

static int
DeleteValueCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS];
    ULONG Type, Element;
    DWORD Error;

    if (Argc < 2)
        return ObjectReferenceFailure(ERROR_FILE_NOT_FOUND);
    Error = OpenObject(Argv[0], Id, &Type);
    if (Error != ERROR_SUCCESS)
        return ObjectReferenceFailure(Error);
    if (!LookupElement(Type, Argv[1], &Element))
    {
        return Fail(L"The element data type specified is not recognized, or does not apply to the\n"
                    L"specified entry.\n" RUN_HELP, ERROR_NOT_FOUND);
    }
    Error = DeleteElement(Id, Element);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_NOT_FOUND;
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to delete the specified data element.\n", Error);
    return Succeed();
}

static LONG
UpdateList(
    _In_ PCWSTR Owner,
    _In_ ULONG Element,
    _In_ PCWSTR Id,
    _In_ BOOL Remove,
    _In_ BOOL First)
{
    WCHAR Old[LIST_MAX * ID_CHARS + 2], New[LIST_MAX * ID_CHARS + 2];
    DWORD Size = sizeof(Old) - 2 * sizeof(WCHAR), Type;
    PCWSTR Item;
    PWSTR Out = New;
    LONG Error;

    ZeroMemory(Old, sizeof(Old));
    Error = ReadElement(Owner, Element, &Type, Old, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_SUCCESS;
    else if (Error == ERROR_SUCCESS && Type != REG_MULTI_SZ)
        Error = ERROR_INVALID_DATA;
    if (Error != ERROR_SUCCESS)
        return Error;

    if (!Remove && First)
    {
        StringCchCopyW(Out, ID_CHARS, Id);
        Out += ID_CHARS;
    }
    for (Item = Old; *Item; Item += wcslen(Item) + 1)
    {
        if (_wcsicmp(Item, Id) == 0 || (SIZE_T)(Out - New) + wcslen(Item) + 2 > ARRAYSIZE(New) - ID_CHARS)
            continue;
        StringCchCopyW(Out, ARRAYSIZE(New) - (Out - New), Item);
        Out += wcslen(Item) + 1;
    }
    if (!Remove && !First)
    {
        StringCchCopyW(Out, ID_CHARS, Id);
        Out += ID_CHARS;
    }
    if (Out == New)
        return DeleteElement(Owner, Element);
    *Out++ = UNICODE_NULL;
    return WriteElement(Owner, Element, REG_MULTI_SZ, New, (DWORD)((Out - New) * sizeof(WCHAR)));
}

static LONG
InsertListAfter(
    _In_ PCWSTR Owner,
    _In_ ULONG Element,
    _In_ PCWSTR After,
    _In_ PCWSTR Id)
{
    WCHAR Old[LIST_MAX * ID_CHARS + 2], New[(LIST_MAX + 1) * ID_CHARS + 2];
    DWORD Size = sizeof(Old) - 2 * sizeof(WCHAR), Type;
    PCWSTR Item;
    PWSTR Out = New;
    BOOL Found = FALSE;

    ZeroMemory(Old, sizeof(Old));
    if (ReadElement(Owner, Element, &Type, Old, &Size) != ERROR_SUCCESS || Type != REG_MULTI_SZ)
        return ERROR_SUCCESS;
    for (Item = Old; *Item; Item += wcslen(Item) + 1)
    {
        StringCchCopyW(Out, ARRAYSIZE(New) - (Out - New), Item);
        Out += wcslen(Item) + 1;
        if (!Found && _wcsicmp(Item, After) == 0)
        {
            Found = TRUE;
            StringCchCopyW(Out, ID_CHARS, Id);
            Out += ID_CHARS;
        }
    }
    if (!Found)
        return ERROR_SUCCESS;
    *Out++ = UNICODE_NULL;
    return WriteElement(Owner, Element, REG_MULTI_SZ, New, (DWORD)((Out - New) * sizeof(WCHAR)));
}

static int
ListCommand(
    _In_ ULONG Element,
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS], List[LIST_MAX * ID_CHARS + 1];
    ULONG Type;
    DWORD Error, Size;
    BOOL AddFirst = FALSE, AddLast = FALSE, Remove = FALSE;
    int Ids = 0, i;

    for (i = 0; i < Argc; i++)
    {
        if (IsSwitch(Argv[i], L"addfirst"))
            AddFirst = TRUE;
        else if (IsSwitch(Argv[i], L"addlast"))
            AddLast = TRUE;
        else if (IsSwitch(Argv[i], L"remove"))
            Remove = TRUE;
        else if (!IsOption(Argv[i]) && Ids == i)
            Ids++;
        else
            return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
    }
    if (Ids == 0)
    {
        /* An empty list is reported with the success status and exit code */
        Fail(L"The entry list data is not valid as specified.\n" RUN_HELP, ERROR_SUCCESS);
        PrintSystemMessage(ERROR_SUCCESS);
        return 0;
    }
    if (AddFirst + AddLast + Remove > 1 || ((AddFirst || AddLast || Remove) && Ids != 1))
    {
        /* FIXME: the message Windows prints for more than one identifier with /addfirst, /addlast or /remove is unverified */
        return Fail(L"The entry list data is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    }
    if (!ReadObjectType(BOOTMGR_ID, &Type))
        return ObjectReferenceFailure(ERROR_FILE_NOT_FOUND);

    if (AddFirst || AddLast || Remove)
    {
        Error = ResolveId(Argv[0], Id);
        if (Error != ERROR_SUCCESS)
            return ObjectReferenceFailure(Error);
        Error = UpdateList(BOOTMGR_ID, Element, Id, Remove, AddFirst);
    }
    else
    {
        Error = BuildIdList(Ids, Argv, List, ARRAYSIZE(List), &Size);
        if (Error != ERROR_SUCCESS)
            return ObjectReferenceFailure(Error);
        Error = WriteElement(BOOTMGR_ID, Element, REG_MULTI_SZ, List, Size);
    }
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to set the specified data element.\n", Error);
    return Succeed();
}

static int
DefaultCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS];
    ULONG Type;
    DWORD Error;

    if (Argc != 1)
        return Fail(L"The set command specified is not valid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    Error = ResolveId(Argv[0], Id);
    if (Error != ERROR_SUCCESS)
        return ObjectReferenceFailure(Error);
    if (!ReadObjectType(BOOTMGR_ID, &Type))
        return ObjectReferenceFailure(ERROR_FILE_NOT_FOUND);
    Error = WriteElement(BOOTMGR_ID, ELEMENT_DEFAULT, REG_SZ, Id, ID_CHARS * sizeof(WCHAR));
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to set the specified data element.\n", Error);
    return Succeed();
}

static int
TimeoutCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    ULONGLONG Seconds;
    ULONG Type;
    DWORD Error;

    if (Argc != 1 || !ParseInteger(Argv[0], &Seconds))
        return Fail(L"The timeout value is not valid as specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    if (!ReadObjectType(BOOTMGR_ID, &Type))
        return ObjectReferenceFailure(ERROR_FILE_NOT_FOUND);
    Error = WriteElement(BOOTMGR_ID, ELEMENT_TIMEOUT, REG_BINARY, &Seconds, sizeof(Seconds));
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to set the specified data element.\n", Error);
    return Succeed();
}

static DWORD
NewObjectId(
    _Out_writes_(ID_CHARS) PWSTR Id)
{
    GUID Guid;
    HRESULT hr = CoCreateGuid(&Guid);

    if (FAILED(hr))
        return ERROR_NOT_ENOUGH_MEMORY;
    return GuidToId(&Guid, Id) ? ERROR_SUCCESS : ERROR_BUFFER_OVERFLOW;
}

static DWORD
CreateObject(
    _In_ PCWSTR Id,
    _In_ ULONG Type,
    _In_opt_ PCWSTR Description)
{
    WCHAR Path[ID_CHARS + 16];
    HKEY Key;
    DWORD Error;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Description", Id)))
        return ERROR_BUFFER_OVERFLOW;
    Error = CreateKey(Objects, Path, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, L"Type", 0, REG_DWORD, (const BYTE*)&Type, sizeof(Type));
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS)
        Modified = TRUE;
    if (Error == ERROR_SUCCESS && SUCCEEDED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements", Id)))
    {
        Error = CreateKey(Objects, Path, &Key);
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
    }
    if (Error == ERROR_SUCCESS && Description)
    {
        Error = WriteElement(Id, ELEMENT_DESCRIPTION, REG_SZ, Description,
                             (DWORD)((wcslen(Description) + 1) * sizeof(WCHAR)));
    }
    if (Error != ERROR_SUCCESS)
        DeleteKeyTree(Objects, Id);
    return Error;
}

static BOOL
LookupNamedType(
    _In_reads_(Count) const NAMED_TYPE* Table,
    _In_ UINT Count,
    _In_ PCWSTR Name,
    _Out_ PULONG Type)
{
    UINT i;

    for (i = 0; i < Count; i++)
    {
        if (_wcsicmp(Table[i].Name, Name) == 0)
        {
            *Type = Table[i].Type;
            return TRUE;
        }
    }
    return FALSE;
}

static int
CreateCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS], Shown[ID_CHARS];
    const WELL_KNOWN* Known = NULL;
    PCWSTR Description = NULL;
    ULONG Type = 0;
    DWORD Error;
    BOOL HaveId = FALSE;
    int i = 0;

    if (Argc > 0 && Argv[0][0] == L'{')
    {
        Known = FindWellKnownAlias(Argv[0]);
        if (Known)
        {
            StringCchCopyW(Id, ARRAYSIZE(Id), Known->Id);
            Type = Known->Type;
        }
        else if (!ParseGuid(Argv[0], Id))
        {
            return Fail(L"The specified entry identifier is not valid.\n", ERROR_INVALID_PARAMETER);
        }
        HaveId = TRUE;
        i++;
    }
    for (; i < Argc; i++)
    {
        if (IsSwitch(Argv[i], L"d") && i + 1 < Argc)
        {
            Description = Argv[++i];
        }
        else if (IsSwitch(Argv[i], L"application") && i + 1 < Argc)
        {
            if (!LookupNamedType(ApplicationTypes, ARRAYSIZE(ApplicationTypes), Argv[++i], &Type) && !Known)
            {
                /* FIXME: the message Windows prints for an unknown application type is unverified */
                return Fail(L"The application type specified is not valid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
            }
        }
        else if (IsSwitch(Argv[i], L"inherit"))
        {
            if (i + 1 < Argc && !IsOption(Argv[i + 1]))
            {
                if (!LookupNamedType(InheritTypes, ARRAYSIZE(InheritTypes), Argv[++i], &Type) && !Known)
                {
                    /* FIXME: the message Windows prints for an unknown inherit type is unverified */
                    return Fail(L"The application type specified is not valid.\n" RUN_HELP,
                                ERROR_INVALID_PARAMETER);
                }
            }
            else if (!Known)
            {
                Type = TYPE_INHERIT_LIBRARY;
            }
        }
        else if (IsSwitch(Argv[i], L"device"))
        {
            if (!Known)
                Type = TYPE_DEVICE;
        }
        else
        {
            return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
        }
    }
    if (Known)
        Type = Known->Type;
    if (Type == 0)
        return Fail(L"An error occurred while attempting the specified create operation.\n", ERROR_NOT_SUPPORTED);
    if (!HaveId)
    {
        Error = NewObjectId(Id);
        if (Error != ERROR_SUCCESS)
            return Fail(L"An error occurred while attempting the specified create operation.\n", Error);
    }
    if (ObjectExists(Id))
    {
        return Fail(L"An error occurred while attempting the specified create operation.\n"
                    L"The specified entry already exists.\n", ERROR_ALREADY_EXISTS);
    }
    Error = CreateObject(Id, Type, Description);
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting the specified create operation.\n", Error);
    if (Known)
        StringCchCopyW(Shown, ARRAYSIZE(Shown), Known->Alias);
    else
        StringCchCopyW(Shown, ARRAYSIZE(Shown), Id);
    ConPrintf(StdOut, L"The entry %s was successfully created.\n", Shown);
    return 0;
}

static int
CopyCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS], NewId[ID_CHARS];
    PCWSTR Description = NULL;
    HKEY From, To;
    ULONG Type;
    DWORD Error;
    int i;

    if (Argc < 1)
        return Fail(L"The specified entry identifier is not valid.\n", ERROR_INVALID_PARAMETER);
    for (i = 1; i < Argc; i++)
    {
        if (IsSwitch(Argv[i], L"d") && i + 1 < Argc)
            Description = Argv[++i];
        else
            return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
    }
    if (!Description)
        return Fail(L"A description for the new entry must be specified.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    Error = OpenObject(Argv[0], Id, &Type);
    if (Error != ERROR_SUCCESS)
        return ObjectReferenceFailure(Error);

    Error = NewObjectId(NewId);
    if (Error == ERROR_SUCCESS)
        Error = OpenKey(Objects, Id, KEY_READ, &From);
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting the specified copy operation.\n", Error);
    Error = CreateKey(Objects, NewId, &To);
    if (Error == ERROR_SUCCESS)
    {
        Error = CopyKeyTree(From, To);
        RegCloseKey(To);
    }
    RegCloseKey(From);
    if (Error == ERROR_SUCCESS)
    {
        Error = WriteElement(NewId, ELEMENT_DESCRIPTION, REG_SZ, Description,
                             (DWORD)((wcslen(Description) + 1) * sizeof(WCHAR)));
    }
    if (Error == ERROR_SUCCESS)
        Error = InsertListAfter(BOOTMGR_ID, ELEMENT_DISPLAY_ORDER, Id, NewId);
    if (Error != ERROR_SUCCESS)
    {
        DeleteKeyTree(Objects, NewId);
        return Fail(L"An error occurred while attempting the specified copy operation.\n", Error);
    }
    ConPrintf(StdOut, L"The entry was successfully copied to %s.\n", NewId);
    return 0;
}

static VOID
RemoveReferences(
    _In_ PCWSTR Id)
{
    WCHAR Path[ID_CHARS + 16], Name[NAME_CHARS], Value[ID_CHARS + 1];
    POBJECT_ENTRY List;
    ULONG Elements[ELEMENTS_MAX], Element;
    DWORD Index, Chars, Size, Type, Count;
    UINT ObjectCount, i;
    HKEY Key;
    PWSTR End;

    List = HeapAlloc(GetProcessHeap(), 0, OBJECTS_MAX * sizeof(*List));
    if (!List)
        return;
    ObjectCount = ListObjects(List);
    for (i = 0; i < ObjectCount; i++)
    {
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Elements", List[i].Id)) ||
            OpenKey(Objects, Path, KEY_READ, &Key) != ERROR_SUCCESS)
        {
            continue;
        }
        for (Index = 0, Count = 0; Count < ARRAYSIZE(Elements); Index++)
        {
            Chars = ARRAYSIZE(Name);
            if (RegEnumKeyExW(Key, Index, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            Element = wcstoul(Name, &End, 16);
            if (*End == UNICODE_NULL &&
                (ELEMENT_FORMAT(Element) == FORMAT_OBJECT || ELEMENT_FORMAT(Element) == FORMAT_OBJECT_LIST))
            {
                Elements[Count++] = Element;
            }
        }
        RegCloseKey(Key);
        for (Index = 0; Index < Count; Index++)
        {
            if (ELEMENT_FORMAT(Elements[Index]) == FORMAT_OBJECT_LIST)
            {
                UpdateList(List[i].Id, Elements[Index], Id, TRUE, FALSE);
                continue;
            }
            Size = sizeof(Value) - sizeof(WCHAR);
            ZeroMemory(Value, sizeof(Value));
            if (ReadElement(List[i].Id, Elements[Index], &Type, Value, &Size) == ERROR_SUCCESS && Type == REG_SZ &&
                _wcsicmp(Value, Id) == 0)
            {
                DeleteElement(List[i].Id, Elements[Index]);
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
}

static int
DeleteCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    WCHAR Id[ID_CHARS];
    BOOL Force = FALSE, Cleanup = TRUE;
    DWORD Error;
    int i;

    if (Argc < 1)
        return Fail(L"The specified entry identifier is not valid.\n", ERROR_INVALID_PARAMETER);
    for (i = 1; i < Argc; i++)
    {
        if (IsSwitch(Argv[i], L"f"))
            Force = TRUE;
        else if (IsSwitch(Argv[i], L"cleanup"))
            Cleanup = TRUE;
        else if (IsSwitch(Argv[i], L"nocleanup"))
            Cleanup = FALSE;
        else
            return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
    }
    Error = ResolveId(Argv[0], Id);
    if (Error == ERROR_INVALID_PARAMETER)
        return Fail(L"The specified entry identifier is not valid.\n", Error);
    if (Error == ERROR_SUCCESS && FindWellKnownId(Id) && !Force)
    {
        return Fail(L"This entry cannot be deleted unless the /f switch is specified on the command\n"
                    L"line.  Run bcdedit /? for more information.\n", ERROR_ACCESS_DENIED);
    }
    if (Error == ERROR_SUCCESS)
        Error = DeleteKeyTree(Objects, Id);
    if (Error != ERROR_SUCCESS)
        return Fail(L"An error occurred while attempting to delete the specified entry.\n", Error);
    if (Cleanup)
        RemoveReferences(Id);
    return Succeed();
}

static int
CreateStoreCommand(
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    static const WCHAR KeyName[] = STORE_KEY_NAME;
    HKEY Root, Key;
    DWORD Error;

    if (Argc < 1 || !Argv[0][0])
        return Fail(L"The store creation operation has failed.\n", ERROR_SYSTEM_DEVICE_NOT_FOUND);
    if (GetFileAttributesW(Argv[0]) != INVALID_FILE_ATTRIBUTES)
        return Fail(L"The store creation operation has failed.\n", ERROR_ALREADY_EXISTS);

    Error = RegLoadAppKeyW(Argv[0], &Root, KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0);
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store creation operation has failed.\n", Error);
    Error = RegCreateKeyExW(Root, L"Description", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, L"KeyName", 0, REG_SZ, (const BYTE*)KeyName, sizeof(KeyName));
        RegCloseKey(Key);
    }
    if (Error == ERROR_SUCCESS)
        Error = RegCreateKeyExW(Root, L"Objects", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    if (Error == ERROR_SUCCESS)
        Error = RegFlushKey(Root);
    RegCloseKey(Root);
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store creation operation has failed.\n", Error);
    return Succeed();
}

static BOOL
EnablePrivilege(
    _In_ PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Enabled = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) &&
        AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL))
    {
        Enabled = GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(Token);
    return Enabled;
}

/* The keys of a saved system store admit only the system, so an administrator opens them with backup rights */
static VOID
UseBackupRights(VOID)
{
    BOOL Backup = EnablePrivilege(SE_BACKUP_NAME);
    BOOL Restore = EnablePrivilege(SE_RESTORE_NAME);

    KeyOptions = Backup && Restore ? REG_OPTION_BACKUP_RESTORE : 0;
}

/* BCD00000000 is the system store, the files take the names after it */
static DWORD
MountStoreFile(
    _In_ PCWSTR Path,
    _Out_writes_(STORE_NAME_CHARS) PWSTR Name)
{
    DWORD Error = ERROR_BUSY, Number;
    HKEY Key;

    for (Number = 1; Number <= MAXBYTE; Number++)
    {
        StringCchPrintfW(Name, STORE_NAME_CHARS, L"BCD%08lu", Number);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Name, KeyOptions, KEY_READ, &Key) == ERROR_SUCCESS)
        {
            RegCloseKey(Key);
            continue;
        }
        Error = RegLoadKeyW(HKEY_LOCAL_MACHINE, Name, Path);
        if (Error == ERROR_SUCCESS)
            return ERROR_SUCCESS;

        /* Another process can have taken the name since */
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Name, KeyOptions, KEY_READ, &Key) != ERROR_SUCCESS)
            break;
        RegCloseKey(Key);
    }
    Name[0] = UNICODE_NULL;
    return Error;
}

static VOID
UnloadStoreFile(
    _Inout_ PSTORE_FILE File)
{
    if (File->Root)
        RegCloseKey(File->Root);
    if (File->Name[0] != UNICODE_NULL)
        RegUnLoadKeyW(HKEY_LOCAL_MACHINE, File->Name);
    ZeroMemory(File, sizeof(*File));
}

static DWORD
LoadStoreFile(
    _In_ PCWSTR Path,
    _In_ REGSAM Access,
    _Out_ PSTORE_FILE File)
{
    ULONG Attempt;
    DWORD Error;

    ZeroMemory(File, sizeof(*File));
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        return GetLastError();
    for (Attempt = 1; ; Attempt++)
    {
        Error = KeyOptions ? MountStoreFile(Path, File->Name) :
                             RegLoadAppKeyW(Path, &File->Root, Access, REG_PROCESS_APPKEY, 0);
        /* A store written a moment ago can still be held by another process, such as a scanner */
        if (Error != ERROR_SHARING_VIOLATION || Attempt >= LOAD_ATTEMPTS)
            break;
        Sleep(LOAD_RETRY_MS);
    }
    if (Error == ERROR_SUCCESS && File->Name[0] != UNICODE_NULL)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, File->Name, KeyOptions, Access, &File->Root);
        if (Error != ERROR_SUCCESS)
            UnloadStoreFile(File);
    }
    return Error;
}

static VOID
CloseStoreRoot(VOID)
{
    if (SystemStore)
        RegCloseKey(Store);
    else
        UnloadStoreFile(&OpenedFile);
    Store = NULL;
}

static DWORD
OpenStore(VOID)
{
    DWORD Error;

    UseBackupRights();
    if (SystemStore)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, STORE_KEY_NAME, KeyOptions, KEY_ALL_ACCESS, &Store);
        if (Error == ERROR_FILE_NOT_FOUND)
            Error = ERROR_SYSTEM_DEVICE_NOT_FOUND;
    }
    else
    {
        Error = LoadStoreFile(StorePath, KEY_ALL_ACCESS, &OpenedFile);
        Store = OpenedFile.Root;
    }
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegCreateKeyExW(Store, L"Objects", 0, NULL, KeyOptions, KEY_ALL_ACCESS, NULL, &Objects, NULL);
    if (Error != ERROR_SUCCESS)
        CloseStoreRoot();
    return Error;
}

static VOID
MarkStoreModified(VOID)
{
    static const DWORD One = 1;
    HKEY Key;

    if (RegCreateKeyExW(Store, L"Description", 0, NULL, KeyOptions, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, L"FirmwareModified", 0, REG_DWORD, (const BYTE*)&One, sizeof(One));
    RegCloseKey(Key);
}

static VOID
CloseStore(VOID)
{
    if (Modified)
        MarkStoreModified();
    RegFlushKey(Store);
    RegCloseKey(Objects);
    Objects = NULL;
    CloseStoreRoot();
}

static int
ExportCommand(
    _In_ PCWSTR Path)
{
    DWORD Error;

    Error = OpenStore();
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store export operation has failed.\n", Error);
    /* FIXME: whether Windows replaces an existing export file is unverified; it is replaced */
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    if (!DeleteFileW(Path) && GetLastError() != ERROR_FILE_NOT_FOUND)
        Error = GetLastError();
    if (Error == ERROR_SUCCESS)
        Error = RegSaveKeyExW(Store, Path, NULL, REG_LATEST_FORMAT);
    CloseStore();
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store export operation has failed.\n", Error);
    return Succeed();
}

static LONG
ClearKey(
    _In_ HKEY Key)
{
    WCHAR Name[NAME_CHARS];
    DWORD Chars;
    LONG Error = ERROR_SUCCESS;

    for (;;)
    {
        Chars = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, 0, Name, &Chars, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Error = DeleteKeyTree(Key, Name);
        if (Error != ERROR_SUCCESS)
            break;
    }
    return Error;
}

static int
ImportCommand(
    _In_ PCWSTR Path)
{
    STORE_FILE Source;
    HKEY From;
    DWORD Error;

    Error = OpenStore();
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store import operation has failed.\n", Error);
    Error = LoadStoreFile(Path, KEY_READ, &Source);
    if (Error == ERROR_SUCCESS)
    {
        Error = OpenKey(Source.Root, L"Objects", KEY_READ, &From);
        if (Error == ERROR_SUCCESS)
        {
            Error = ClearKey(Objects);
            if (Error == ERROR_SUCCESS)
                Error = CopyKeyTree(From, Objects);
            Modified = TRUE;
            RegCloseKey(From);
        }
        UnloadStoreFile(&Source);
    }
    CloseStore();
    if (Error != ERROR_SUCCESS)
        return Fail(L"The store import operation has failed.\n", Error);
    return Succeed();
}

static int
SysStoreCommand(
    _In_ PCWSTR Device)
{
    static const PCWSTR StorePaths[] = { L"\\EFI\\LiberNT\\Boot\\BCD", L"\\Boot\\BCD" };
    WCHAR Volume[MAX_PATH], File[MAX_PATH];
    BCDDEV_PARTITION Partition;
    DWORD Error = ERROR_INVALID_PARAMETER;
    UINT i;

    if (wcslen(Device) == 2 && iswalpha(Device[0]) && Device[1] == L':')
        StringCchPrintfW(Volume, ARRAYSIZE(Volume), L"\\\\.\\%c:", Device[0]);
    else if (Device[0] != L'\\' || FAILED(StringCchPrintfW(Volume, ARRAYSIZE(Volume), L"\\\\?\\GLOBALROOT%s", Device)))
        return Fail(L"The set system store device command has failed.\n", ERROR_GEN_FAILURE);
    if (BcdDevQueryVolume(Volume, &Partition) != ERROR_SUCCESS)
        return Fail(L"The set system store device command has failed.\n", ERROR_GEN_FAILURE);

    for (i = 0; i < ARRAYSIZE(StorePaths); i++)
    {
        if (FAILED(StringCchPrintfW(File, ARRAYSIZE(File), L"%s%s", Volume, StorePaths[i])) ||
            GetFileAttributesW(File) == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }
        UseBackupRights();
        Error = RegUnLoadKeyW(HKEY_LOCAL_MACHINE, STORE_KEY_NAME);
        if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_INVALID_PARAMETER)
            Error = ERROR_SUCCESS;
        if (Error == ERROR_SUCCESS)
            Error = RegLoadKeyW(HKEY_LOCAL_MACHINE, STORE_KEY_NAME, File);
        break;
    }
    /* TODO: the device is not checked to be a system partition */
    if (Error != ERROR_SUCCESS)
        return Fail(L"The set system store device command has failed.\n", Error);
    return Succeed();
}

static int
StoreCommand(
    _In_ PCWSTR Command,
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    if (IsSwitch(Command, L"export"))
    {
        if (Argc < 1 || !SystemStore)
            return Fail(L"The store export command is invalid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
        return ExportCommand(Argv[0]);
    }
    if (IsSwitch(Command, L"import"))
    {
        if (Argc < 1 || !SystemStore || (Argc > 1 && !IsSwitch(Argv[1], L"clean")))
            return Fail(L"The store import command is invalid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
        /* TODO: /clean has no firmware boot entries to remove */
        return ImportCommand(Argv[0]);
    }
    if (Argc != 1 || !SystemStore)
        return Fail(L"The set system store device command is invalid.\n" RUN_HELP, ERROR_INVALID_PARAMETER);
    return SysStoreCommand(Argv[0]);
}

static VOID
PrintUsage(VOID)
{
    ConPuts(StdOut,
            L"\nBCDEDIT - Boot Configuration Data Store Editor\n\n"
            L"bcdedit [/store <file>] [/v] <command> [<arguments>]\n\n"
            L"/createstore <file>                      Creates a new and empty store.\n"
            L"/export <file>                           Saves the system store to a file.\n"
            L"/import <file> [/clean]                  Replaces the system store with a saved one.\n"
            L"/sysstore <volume>                       Loads the system store of another system partition.\n"
            L"/enum [<type>|<id>]                      Lists entries: active, all, firmware, bootapp,\n"
            L"                                         bootmgr, osloader, resume, memdiag, inherit.\n"
            L"/create [<id>] /d <text> /application <type> | /inherit [<type>] | /device\n"
            L"                                         Creates an entry.\n"
            L"/copy <id> /d <text>                     Copies an entry.\n"
            L"/delete <id> [/f] [/cleanup|/nocleanup]  Deletes an entry.\n"
            L"/set [<id>] <element> <value>            Sets an entry option.\n"
            L"/deletevalue <id> <element>              Deletes an entry option.\n"
            L"/default <id>                            Sets the default entry.\n"
            L"/displayorder <id>... [/addfirst|/addlast|/remove]\n"
            L"/toolsdisplayorder <id>... [/addfirst|/addlast|/remove]\n"
            L"/bootsequence <id>... [/addfirst|/addlast|/remove]\n"
            L"                                         Sets the one-time boot sequence.\n"
            L"/timeout <seconds>                       Sets the boot manager time-out.\n"
            L"/debug [<id>] on | off                   Enables or disables kernel debugging.\n"
            L"/bootdebug [<id>] on | off               Enables or disables boot debugging.\n"
            L"/ems [<id>] on | off                     Enables or disables Emergency Management\n"
            L"                                         Services for an operating system.\n"
            L"/bootems [<id>] on | off                 Enables or disables Emergency Management\n"
            L"                                         Services for a boot application.\n");
}

static int
RunCommand(
    _In_ PCWSTR Command,
    _In_ int Argc,
    _In_reads_(Argc) PWSTR* Argv)
{
    if (IsSwitch(Command, L"enum"))
        return EnumCommand(Argc, Argv);
    if (IsSwitch(Command, L"create"))
        return CreateCommand(Argc, Argv);
    if (IsSwitch(Command, L"copy"))
        return CopyCommand(Argc, Argv);
    if (IsSwitch(Command, L"delete"))
        return DeleteCommand(Argc, Argv);
    if (IsSwitch(Command, L"set"))
        return SetCommand(Argc, Argv);
    if (IsSwitch(Command, L"deletevalue"))
        return DeleteValueCommand(Argc, Argv);
    if (IsSwitch(Command, L"default"))
        return DefaultCommand(Argc, Argv);
    if (IsSwitch(Command, L"timeout"))
        return TimeoutCommand(Argc, Argv);
    if (IsSwitch(Command, L"displayorder"))
        return ListCommand(ELEMENT_DISPLAY_ORDER, Argc, Argv);
    if (IsSwitch(Command, L"toolsdisplayorder"))
        return ListCommand(ELEMENT_TOOLS_ORDER, Argc, Argv);
    if (IsSwitch(Command, L"bootsequence"))
        return ListCommand(ELEMENT_BOOT_SEQUENCE, Argc, Argv);
    if (IsSwitch(Command, L"debug"))
        return SwitchCommand(ELEMENT_DEBUG, Argc, Argv);
    if (IsSwitch(Command, L"bootdebug"))
        return SwitchCommand(ELEMENT_BOOT_DEBUG, Argc, Argv);
    if (IsSwitch(Command, L"ems"))
        return SwitchCommand(ELEMENT_EMS, Argc, Argv);
    if (IsSwitch(Command, L"bootems"))
        return SwitchCommand(ELEMENT_BOOT_EMS, Argc, Argv);
    /* TODO: /mirror, /dbgsettings, /emssettings and /hypervisorsettings are missing */
    return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
}

int
wmain(
    _In_ int argc,
    _In_reads_(argc) WCHAR* argv[])
{
    PWSTR* Args;
    PCWSTR Command = L"/enum";
    DWORD Error;
    int Count = 0, Result, i;

    ConInitStdStreams();

    Args = HeapAlloc(GetProcessHeap(), 0, (argc + 1) * sizeof(*Args));
    if (!Args)
        return 1;
    for (i = 1; i < argc; i++)
    {
        if (IsSwitch(argv[i], L"store"))
        {
            if (i + 1 >= argc || IsOption(argv[i + 1]))
            {
                HeapFree(GetProcessHeap(), 0, Args);
                return Fail(L"The specified store parameter is not valid.\n"
                            L"Run bcdedit /? for command line assistance.\n", ERROR_SUCCESS);
            }
            StorePath = argv[++i];
            SystemStore = FALSE;
        }
        else if (IsSwitch(argv[i], L"v"))
        {
            Verbose = TRUE;
        }
        else
        {
            Args[Count++] = argv[i];
        }
    }

    if (Count > 0 && (IsSwitch(Args[0], L"?") || IsSwitch(Args[0], L"help")))
    {
        PrintUsage();
        HeapFree(GetProcessHeap(), 0, Args);
        return 0;
    }
    if (Count > 0 && IsSwitch(Args[0], L"createstore"))
    {
        Result = CreateStoreCommand(Count - 1, Args + 1);
        HeapFree(GetProcessHeap(), 0, Args);
        return Result;
    }
    if (Count > 0)
    {
        if (!IsOption(Args[0]))
        {
            HeapFree(GetProcessHeap(), 0, Args);
            return Fail(L"An unknown command was specified.\n" RUN_HELP, ERROR_SUCCESS);
        }
        Command = Args[0];
    }

    if (IsSwitch(Command, L"export") || IsSwitch(Command, L"import") || IsSwitch(Command, L"sysstore"))
    {
        Result = StoreCommand(Command, Count - 1, Args + 1);
        HeapFree(GetProcessHeap(), 0, Args);
        return Result;
    }

    Error = OpenStore();
    if (Error != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, Args);
        return Fail(L"The boot configuration data store could not be opened.\n", Error);
    }
    ReadCurrentId();
    if (!ReadBootManagerDefault(DefaultId))
        DefaultId[0] = UNICODE_NULL;

    Result = RunCommand(Command, Count > 0 ? Count - 1 : 0, Args + 1);

    CloseStore();
    HeapFree(GetProcessHeap(), 0, Args);
    return Result;
}
