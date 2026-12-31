/*
 * SetupAPI interface-related functions
 *
 * Copyright 2000 Andreas Mohr for CodeWeavers
 *           2005-2006 Herv� Poussineau (hpoussin@reactos.org)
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
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 * Copyright 2026 LiberNT
 */

#include "setupapi_private.h"

#define LINK_PREFIX_LENGTH 4

static const WCHAR AddInterface[] = L"AddInterface";
static const WCHAR InterfacesSuffix[] = L".Interfaces";

static BOOL
SETUP_GuidFromString(
    PCWSTR Text,
    GUID *Guid)
{
    WCHAR Digits[MAX_GUID_STRING_LEN - 2];

    if (wcslen(Text) != MAX_GUID_STRING_LEN - 1 || Text[0] != L'{' || Text[MAX_GUID_STRING_LEN - 2] != L'}')
        return FALSE;
    memcpy(Digits, Text + 1, sizeof(Digits) - sizeof(WCHAR));
    Digits[ARRAYSIZE(Digits) - 1] = UNICODE_NULL;
    return UuidFromStringW(Digits, Guid) == RPC_S_OK;
}

static LONG
SETUP_ReadString(
    HKEY Key,
    PCWSTR Name,
    PWSTR *Value)
{
    DWORD Size = 0, Type;
    PWSTR Text;
    LONG Error;

    *Value = NULL;
    Error = RegQueryValueExW(Key, Name, NULL, &Type, NULL, &Size);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Type != REG_SZ)
        return ERROR_GEN_FAILURE;
    Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + sizeof(WCHAR));
    if (!Text)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = RegQueryValueExW(Key, Name, NULL, NULL, (BYTE *)Text, &Size);
    if (Error != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, Text);
        return Error;
    }
    *Value = Text;
    return ERROR_SUCCESS;
}

static BOOL
SETUP_IsSameLink(
    PCWSTR First,
    PCWSTR Second)
{
    return wcslen(First) > LINK_PREFIX_LENGTH && wcslen(Second) > LINK_PREFIX_LENGTH &&
           !_wcsicmp(First + LINK_PREFIX_LENGTH, Second + LINK_PREFIX_LENGTH);
}

BOOL
CreateDeviceInterface(
    struct DeviceInfo *Device,
    PCWSTR Link,
    CONST GUID *InterfaceGuid,
    struct DeviceInterface **Created)
{
    SIZE_T LinkSize = (wcslen(Link) + 1) * sizeof(WCHAR);
    struct DeviceInterface *Interface;

    Interface = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                          FIELD_OFFSET(struct DeviceInterface, SymbolicLink) + LinkSize);
    *Created = Interface;
    if (Interface)
    {
        Interface->DeviceInfo = Device;
        Interface->InterfaceClassGuid = *InterfaceGuid;
        memcpy(Interface->SymbolicLink, Link, LinkSize);
    }
    else
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    return Interface != NULL;
}

BOOL
DestroyDeviceInterface(
    struct DeviceInterface *Interface)
{
    HANDLE Heap = GetProcessHeap();

    return HeapFree(Heap, 0, Interface);
}

LPWSTR
CreateSymbolicLink(
    LPGUID InterfaceGuid,
    PCWSTR ReferenceString,
    struct DeviceInfo *Device)
{
    WCHAR GuidString[MAX_GUID_STRING_LEN];
    BOOL HasReference = ReferenceString && *ReferenceString;
    SIZE_T Length;
    PWSTR Link, Current;

    if (pSetupStringFromGuid(InterfaceGuid, GuidString, ARRAYSIZE(GuidString)) != ERROR_SUCCESS)
        return NULL;
    Length = LINK_PREFIX_LENGTH + wcslen(Device->instanceId) + 1 + wcslen(GuidString) + 1;
    if (HasReference)
        Length += 1 + wcslen(ReferenceString);
    Link = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Link)
        return NULL;

    wcscpy(Link, L"\\\\?\\");
    wcscat(Link, Device->instanceId);
    for (Current = Link + LINK_PREFIX_LENGTH; *Current; Current++)
    {
        if (*Current == L'\\')
            *Current = L'#';
    }
    wcscat(Link, L"#");
    wcscat(Link, GuidString);
    if (HasReference)
    {
        wcscat(Link, L"\\");
        wcscat(Link, ReferenceString);
    }
    return CharLowerW(Link);
}

PWSTR
SETUP_GetPresentInterfaces(
    CONST GUID *InterfaceGuid)
{
    CONFIGRET Result;
    ULONG Length;
    PWSTR List;

    do
    {
        Length = 0;
        Result = CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)InterfaceGuid, NULL,
                                                    CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (Result != CR_SUCCESS || Length < 2)
            return NULL;
        List = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
        if (!List)
            return NULL;
        Result = CM_Get_Device_Interface_ListW((LPGUID)InterfaceGuid, NULL, List, Length,
                                               CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (Result != CR_SUCCESS)
        {
            HeapFree(GetProcessHeap(), 0, List);
            List = NULL;
        }
    } while (Result == CR_BUFFER_SMALL);
    return List;
}

BOOL
SETUP_IsInterfacePresent(
    PCWSTR Present,
    PCWSTR SymbolicLink)
{
    if (!Present)
        return FALSE;
    for (; *Present; Present += wcslen(Present) + 1)
    {
        if (SETUP_IsSameLink(Present, SymbolicLink))
            return TRUE;
    }
    return FALSE;
}

static BOOL
SETUP_DeviceHasInterface(
    struct DeviceInfo *Device,
    CONST GUID *InterfaceGuid,
    PCWSTR Link)
{
    struct DeviceInterface *Interface;
    PLIST_ENTRY Entry;

    for (Entry = Device->InterfaceListHead.Flink; Entry != &Device->InterfaceListHead; Entry = Entry->Flink)
    {
        Interface = CONTAINING_RECORD(Entry, struct DeviceInterface, ListEntry);
        if (IsEqualGUID(&Interface->InterfaceClassGuid, InterfaceGuid) &&
            SETUP_IsSameLink(Interface->SymbolicLink, Link))
            return TRUE;
    }
    return FALSE;
}

static VOID
SETUP_OrderPresentDevices(
    struct DeviceInfoSet *Set,
    PLIST_ENTRY Last,
    CONST GUID *InterfaceGuid,
    PCWSTR Present)
{
    PLIST_ENTRY Entry;

    if (!Present)
        return;
    for (; *Present; Present += wcslen(Present) + 1)
    {
        for (Entry = Last->Flink; Entry != &Set->ListHead; Entry = Entry->Flink)
        {
            if (SETUP_DeviceHasInterface(CONTAINING_RECORD(Entry, struct DeviceInfo, ListEntry), InterfaceGuid, Present))
            {
                RemoveEntryList(Entry);
                InsertHeadList(Last, Entry);
                Last = Entry;
                break;
            }
        }
    }
}

static LONG
SETUP_GetDeviceClass(
    HKEY MachineKey,
    PCWSTR InstanceId,
    GUID *ClassGuid)
{
    HKEY EnumKey, DeviceKey;
    PWSTR Text;
    LONG Error;

    *ClassGuid = GUID_NULL;
    Error = RegOpenKeyExW(MachineKey, REGSTR_PATH_SYSTEMENUM, 0, READ_CONTROL, &EnumKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegOpenKeyExW(EnumKey, InstanceId, 0, KEY_QUERY_VALUE, &DeviceKey);
    RegCloseKey(EnumKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SETUP_ReadString(DeviceKey, REGSTR_VAL_CLASSGUID, &Text);
    RegCloseKey(DeviceKey);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!SETUP_GuidFromString(Text, ClassGuid))
        Error = ERROR_GEN_FAILURE;
    HeapFree(GetProcessHeap(), 0, Text);
    return Error;
}

static LONG
SETUP_AddInterface(
    struct DeviceInfoSet *Set,
    PCWSTR InstanceId,
    CONST GUID *ClassGuid,
    CONST GUID *InterfaceGuid,
    PCWSTR Link,
    BOOL Active)
{
    struct DeviceInterface *Interface;
    struct DeviceInfo *Device = NULL;
    PLIST_ENTRY Entry;

    for (Entry = Set->ListHead.Flink; Entry != &Set->ListHead; Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, struct DeviceInfo, ListEntry);
        if (!_wcsicmp(Device->instanceId, InstanceId))
            break;
    }
    if (Entry == &Set->ListHead)
    {
        if (!CreateDeviceInfo(Set, InstanceId, ClassGuid, &Device))
            return GetLastError();
        InsertTailList(&Set->ListHead, &Device->ListEntry);
    }

    if (!CreateDeviceInterface(Device, Link, InterfaceGuid, &Interface))
        return GetLastError();
    if (Active)
        Interface->Flags |= SPINT_ACTIVE;
    InsertTailList(&Device->InterfaceListHead, &Interface->ListEntry);
    return ERROR_SUCCESS;
}

static LONG
SETUP_AddDeviceInterfaces(
    struct DeviceInfoSet *Set,
    HKEY DeviceKey,
    PCWSTR InstanceId,
    CONST GUID *ClassGuid,
    CONST GUID *InterfaceGuid,
    PCWSTR Present,
    BOOL OnlyPresent)
{
    WCHAR Name[MAX_PATH];
    HKEY ReferenceKey;
    DWORD Index, Length;
    PWSTR Link;
    BOOL Active;
    LONG Error;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(DeviceKey, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return ERROR_SUCCESS;
        if (Error != ERROR_SUCCESS)
            return Error;
        if (Name[0] != L'#')
            continue;

        Error = RegOpenKeyExW(DeviceKey, Name, 0, KEY_QUERY_VALUE, &ReferenceKey);
        if (Error == ERROR_FILE_NOT_FOUND)
            continue;
        if (Error != ERROR_SUCCESS)
            return Error;
        Error = SETUP_ReadString(ReferenceKey, L"SymbolicLink", &Link);
        RegCloseKey(ReferenceKey);
        if (Error == ERROR_GEN_FAILURE || Error == ERROR_NOT_ENOUGH_MEMORY)
            return Error;
        if (Error != ERROR_SUCCESS)
            continue;

        Active = SETUP_IsInterfacePresent(Present, Link);
        if (Active || !OnlyPresent)
            Error = SETUP_AddInterface(Set, InstanceId, ClassGuid, InterfaceGuid, Link, Active);
        HeapFree(GetProcessHeap(), 0, Link);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static LONG
SETUP_AddDevice(
    struct DeviceInfoSet *Set,
    HKEY InterfaceKey,
    PCWSTR KeyName,
    CONST GUID *InterfaceGuid,
    PCWSTR WantedInstance,
    PCWSTR Present,
    BOOL OnlyPresent)
{
    PWSTR InstanceId = NULL;
    GUID ClassGuid;
    HKEY DeviceKey;
    LONG Error;

    Error = RegOpenKeyExW(InterfaceKey, KeyName, 0, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, &DeviceKey);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;

    Error = SETUP_ReadString(DeviceKey, L"DeviceInstance", &InstanceId);
    if (Error == ERROR_SUCCESS && (!WantedInstance || !_wcsicmp(WantedInstance, InstanceId)))
    {
        Error = SETUP_GetDeviceClass(Set->HKLM, InstanceId, &ClassGuid);
        if (Error == ERROR_SUCCESS &&
            (IsEqualGUID(&Set->ClassGuid, &GUID_NULL) || IsEqualGUID(&Set->ClassGuid, &ClassGuid)))
            Error = SETUP_AddDeviceInterfaces(Set, DeviceKey, InstanceId, &ClassGuid, InterfaceGuid, Present, OnlyPresent);
    }
    HeapFree(GetProcessHeap(), 0, InstanceId);
    RegCloseKey(DeviceKey);
    return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
}

LONG
SETUP_CreateInterfaceList(
    struct DeviceInfoSet *Set,
    PCWSTR Machine,
    CONST GUID *InterfaceGuid,
    PCWSTR WantedInstance,
    BOOL OnlyPresent)
{
    PLIST_ENTRY Last = Set->ListHead.Blink;
    WCHAR Name[MAX_PATH];
    DWORD Index, Length;
    HKEY InterfaceKey;
    PWSTR Present;
    LONG Error;

    InterfaceKey = SetupDiOpenClassRegKeyExW(InterfaceGuid, KEY_ENUMERATE_SUB_KEYS, DIOCR_INTERFACE, Machine, NULL);
    if (InterfaceKey == INVALID_HANDLE_VALUE)
        return ERROR_SUCCESS;

    Present = SETUP_GetPresentInterfaces(InterfaceGuid);
    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(InterfaceKey, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error != ERROR_SUCCESS)
            break;
        if (Name[0] != L'#')
            continue;
        Error = SETUP_AddDevice(Set, InterfaceKey, Name, InterfaceGuid, WantedInstance, Present, OnlyPresent);
        if (Error != ERROR_SUCCESS)
            break;
    }
    if (Error == ERROR_NO_MORE_ITEMS)
    {
        Error = ERROR_SUCCESS;
        if (OnlyPresent && (!Machine || !*Machine))
            SETUP_OrderPresentDevices(Set, Last, InterfaceGuid, Present);
    }
    HeapFree(GetProcessHeap(), 0, Present);
    RegCloseKey(InterfaceKey);
    return Error;
}

LONG
SETUP_CreateAllInterfaceLists(
    struct DeviceInfoSet *list,
    PCWSTR MachineName,
    PCWSTR DeviceInstanceW,
    BOOL OnlyPresentInterfaces)
{
    WCHAR Name[MAX_PATH];
    GUID InterfaceGuid;
    HKEY ClassesKey;
    DWORD Index, Length;
    LONG Error;

    Error = RegOpenKeyExW(list->HKLM, REGSTR_PATH_DEVICE_CLASSES, 0, KEY_ENUMERATE_SUB_KEYS, &ClassesKey);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(ClassesKey, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error != ERROR_SUCCESS)
            break;
        if (!SETUP_GuidFromString(Name, &InterfaceGuid))
            continue;
        Error = SETUP_CreateInterfaceList(list, MachineName, &InterfaceGuid, DeviceInstanceW, OnlyPresentInterfaces);
        if (Error != ERROR_SUCCESS)
            break;
    }
    RegCloseKey(ClassesKey);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
}

static BOOL
SETUP_InstallInterface(
    HDEVINFO DeviceInfoSet,
    PSP_DEVINFO_DATA DeviceInfoData,
    HINF Inf,
    PINFCONTEXT Line,
    CONST GUID *InterfaceGuid)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    WCHAR Reference[MAX_PATH], Section[LINE_LEN];
    INT Flags;
    DWORD Error = NO_ERROR;
    HKEY Key;

    if (!SetupGetStringFieldW(Line, 2, Reference, ARRAYSIZE(Reference), NULL))
        Reference[0] = UNICODE_NULL;
    if (!SetupGetStringFieldW(Line, 3, Section, ARRAYSIZE(Section), NULL))
        Section[0] = UNICODE_NULL;
    if (SetupGetIntField(Line, 4, &Flags) && Flags != 0)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (!SetupDiCreateDeviceInterfaceW(DeviceInfoSet, DeviceInfoData, InterfaceGuid,
                                       Reference[0] ? Reference : NULL, 0, &Interface))
        return FALSE;
    if (!Section[0])
        return TRUE;

    Key = SetupDiCreateDeviceInterfaceRegKeyW(DeviceInfoSet, &Interface, 0, KEY_READ | KEY_WRITE, NULL, NULL);
    if (Key == INVALID_HANDLE_VALUE)
        return FALSE;
    /* TODO: Only the registry entries of the section are installed */
    if (!SetupInstallFromInfSectionW(NULL, Inf, Section, SPINST_REGISTRY, Key, NULL, 0, NULL, NULL, NULL, NULL))
        Error = GetLastError();
    RegCloseKey(Key);
    SetLastError(Error);
    return Error == NO_ERROR;
}

static BOOL
SETUP_ProcessInterfaceSection(
    HDEVINFO DeviceInfoSet,
    PSP_DEVINFO_DATA DeviceInfoData,
    HINF Inf,
    PCWSTR Section,
    BOOL Install)
{
    WCHAR GuidString[MAX_GUID_STRING_LEN];
    INFCONTEXT Line;
    GUID Guid;
    BOOL Found;

    for (Found = SetupFindFirstLineW(Inf, Section, AddInterface, &Line);
         Found;
         Found = SetupFindNextMatchLineW(&Line, AddInterface, &Line))
    {
        if (!SetupGetStringFieldW(&Line, 1, GuidString, ARRAYSIZE(GuidString), NULL) ||
            !SETUP_GuidFromString(GuidString, &Guid))
        {
            SetLastError(ERROR_BAD_INTERFACE_INSTALLSECT);
            return FALSE;
        }
        if (Install && !SETUP_InstallInterface(DeviceInfoSet, DeviceInfoData, Inf, &Line, &Guid))
            return FALSE;
    }
    return TRUE;
}

static BOOL
SETUP_ProcessInterfaceSections(
    HDEVINFO DeviceInfoSet,
    PSP_DEVINFO_DATA DeviceInfoData,
    HINF Inf,
    PCWSTR Section,
    BOOL Install)
{
    WCHAR Needed[LINE_LEN];
    INFCONTEXT Line;
    DWORD Field;

    /* TODO: The [InterfaceInstall32] sections of new interface classes are not installed */
    if (!SETUP_ProcessInterfaceSection(DeviceInfoSet, DeviceInfoData, Inf, Section, Install))
        return FALSE;
    if (!SetupFindFirstLineW(Inf, Section, L"Needs", &Line))
        return TRUE;
    for (Field = 1; Field <= SetupGetFieldCount(&Line); Field++)
    {
        if (SetupGetStringFieldW(&Line, Field, Needed, ARRAYSIZE(Needed), NULL) &&
            !SETUP_ProcessInterfaceSection(DeviceInfoSet, DeviceInfoData, Inf, Needed, Install))
            return FALSE;
    }
    return TRUE;
}

static VOID
SETUP_AppendIncludedInfs(
    HINF Inf,
    PCWSTR Section)
{
    WCHAR Name[MAX_PATH];
    INFCONTEXT Line;
    DWORD Field;

    if (!SetupFindFirstLineW(Inf, Section, L"Include", &Line))
        return;
    for (Field = 1; Field <= SetupGetFieldCount(&Line); Field++)
    {
        if (SetupGetStringFieldW(&Line, Field, Name, ARRAYSIZE(Name), NULL))
            SetupOpenAppendInfFileW(Name, Inf, NULL);
    }
}

BOOL WINAPI
SetupDiInstallDeviceInterfaces(
    HDEVINFO DeviceInfoSet,
    PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *Set = DeviceInfoSet;
    SP_DEVINSTALL_PARAMS_W Params = { sizeof(Params) };
    WCHAR Section[LINE_LEN + ARRAYSIZE(InterfacesSuffix)];
    struct DriverInfoElement *Driver;
    HINF Inf;

    TRACE("%p %p\n", DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInfoSet == INVALID_HANDLE_VALUE || Set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA) || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (!SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &Params))
        return FALSE;
    Driver = (struct DriverInfoElement *)Params.ClassInstallReserved;
    if (!Driver)
    {
        SetLastError(NO_ERROR);
        return TRUE;
    }

    Inf = Driver->InfFileDetails->hInf;
    if (!SetupDiGetActualSectionToInstallW(Inf, Driver->Details.SectionName, Section, LINE_LEN, NULL, NULL))
        return FALSE;
    wcscat(Section, InterfacesSuffix);

    SETUP_AppendIncludedInfs(Inf, Section);
    if (!SETUP_ProcessInterfaceSections(DeviceInfoSet, DeviceInfoData, Inf, Section, FALSE) ||
        !SETUP_ProcessInterfaceSections(DeviceInfoSet, DeviceInfoData, Inf, Section, TRUE))
        return FALSE;
    SetLastError(NO_ERROR);
    return TRUE;
}
