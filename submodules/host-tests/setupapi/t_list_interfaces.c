/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device set lists the interfaces of the registry with their devices, state and order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/setupapi/interface.c"
#include <hostcheck.h>
#include "setupstubs.h"

#define FIRST L"{11111111-1111-1111-1111-111111111111}"
#define SECOND L"{22222222-2222-2222-2222-222222222222}"
#define MOUSE L"{33333333-3333-3333-3333-333333333333}"
#define SOUND L"{44444444-4444-4444-4444-444444444444}"
#define TEN L"0123456789"
#define LONG_NAME TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN
#define LINK(Device, Class, Reference) L"\\\\?\\" Device L"#" Class Reference

enum { NONE, MACHINE, CLASSES, CLASS1, CLASS2, ENUMERATED, KEY_A, KEY_B, KEY_GONE, KEY_PLAIN, KEY_NO_INSTANCE, KEY_S };

struct Node
{
    UINT Id, Parent;
    PCWSTR Name;
    PCWSTR ValueName, Value;
    DWORD Type;
};

const GUID GUID_NULL;

static struct Node Nodes[] =
{
    { CLASSES, MACHINE, REGSTR_PATH_DEVICE_CLASSES },
    { ENUMERATED, MACHINE, REGSTR_PATH_SYSTEMENUM },
    { CLASS1, CLASSES, FIRST },
    { 20, CLASSES, L"Properties" },
    { CLASS2, CLASSES, SECOND },

    { 30, ENUMERATED, L"HID\\A\\1", L"ClassGUID", MOUSE, REG_SZ },
    { 31, ENUMERATED, L"HID\\B\\1", L"ClassGUID", MOUSE, REG_SZ },
    { 32, ENUMERATED, L"HDA\\S\\1", L"ClassGUID", SOUND, REG_SZ },

    { KEY_A, CLASS1, L"##?#HID#A#1", L"DeviceInstance", L"HID\\A\\1", REG_SZ },
    { 40, KEY_A, L"#", L"SymbolicLink", LINK(L"HID#A#1", FIRST, L""), REG_SZ },
    { 41, KEY_A, L"#off", L"SymbolicLink", LINK(L"HID#A#1", FIRST, L"\\off"), REG_SZ },
    { 42, KEY_A, L"#empty" },
    { 43, KEY_A, L"Properties", L"SymbolicLink", LINK(L"HID#A#1", FIRST, L"\\wrong"), REG_SZ },
    { KEY_PLAIN, CLASS1, L"Plain", L"DeviceInstance", L"HID\\A\\1", REG_SZ },
    { 44, KEY_PLAIN, L"#", L"SymbolicLink", LINK(L"HID#A#1", FIRST, L"\\plain"), REG_SZ },
    { KEY_NO_INSTANCE, CLASS1, L"##?#HID#N#1" },
    { 45, KEY_NO_INSTANCE, L"#", L"SymbolicLink", LINK(L"HID#N#1", FIRST, L""), REG_SZ },
    { KEY_GONE, CLASS1, L"##?#HID#GONE#1", L"DeviceInstance", L"HID\\GONE\\1", REG_SZ },
    { 46, KEY_GONE, L"#", L"SymbolicLink", LINK(L"HID#GONE#1", FIRST, L""), REG_SZ },
    { KEY_B, CLASS1, L"##?#HID#B#1", L"DeviceInstance", L"hid\\b\\1", REG_SZ },
    { 47, KEY_B, L"#", L"SymbolicLink", LINK(L"HID#B#1", FIRST, L""), REG_SZ },
    { KEY_S, CLASS2, L"##?#HDA#S#1", L"DeviceInstance", L"HDA\\S\\1", REG_SZ },
    { 48, KEY_S, L"#long", L"SymbolicLink", LINK(L"HDA#S#1", SECOND, L"\\" LONG_NAME), REG_SZ },
};

static const WCHAR Present1[] = L"\\??\\hid#b#1#" FIRST L"\0\\??\\hid#a#1#" FIRST L"\0";
static const WCHAR Present2[] = L"\\??\\hda#s#1#" SECOND L"\\" LONG_NAME L"\0";

static struct DeviceInfoSet Set;
static UINT OpenKeys, SmallBuffers, ListCalls;
static char Listing[512];

static BOOL ParseGuid(PCWSTR Text, GUID *Guid)
{
    WCHAR Digits[37];

    memcpy(Digits, Text + 1, sizeof(Digits));
    Digits[36] = 0;
    return UuidFromStringW(Digits, Guid) == RPC_S_OK;
}

static HKEY KeyOf(UINT Id)
{
    OpenKeys++;
    return (HKEY)(ULONG_PTR)Id;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(OpenKeys-- > 0 && Key);
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    UINT Index;

    (void)Options; (void)Access;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Parent == (ULONG_PTR)Key && !_wcsicmp(Nodes[Index].Name, Name))
        {
            *Result = KeyOf(Nodes[Index].Id);
            return ERROR_SUCCESS;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegEnumKeyExW(HKEY Key, DWORD Wanted, LPWSTR Name, LPDWORD Length, LPDWORD Reserved, LPWSTR Class,
                          LPDWORD ClassLength, PFILETIME Time)
{
    UINT Index;

    (void)Reserved; (void)Class; (void)ClassLength; (void)Time;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Parent != (ULONG_PTR)Key || Wanted--)
            continue;
        if (*Length <= wcslen(Nodes[Index].Name))
            return ERROR_MORE_DATA;
        wcscpy(Name, Nodes[Index].Name);
        *Length = (DWORD)wcslen(Name);
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD Needed, Room = *Size;
    UINT Index;

    (void)Reserved;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Id != (ULONG_PTR)Key || !Nodes[Index].ValueName || _wcsicmp(Nodes[Index].ValueName, Name))
            continue;
        Needed = (DWORD)(wcslen(Nodes[Index].Value) + 1) * sizeof(WCHAR);
        if (Type)
            *Type = Nodes[Index].Type;
        *Size = Needed;
        if (!Data)
            return ERROR_SUCCESS;
        if (Room < Needed)
            return ERROR_MORE_DATA;
        memcpy(Data, Nodes[Index].Value, Needed);
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

HKEY WINAPI SetupDiOpenClassRegKeyExW(const GUID *Class, REGSAM Access, DWORD Flags, PCWSTR Machine, PVOID Reserved)
{
    (void)Access; (void)Machine; (void)Reserved;
    HOST_CHECK(Flags == DIOCR_INTERFACE);
    if (Class->Data1 == 0x11111111)
        return KeyOf(CLASS1);
    if (Class->Data1 == 0x22222222)
        return KeyOf(CLASS2);
    return INVALID_HANDLE_VALUE;
}

static const WCHAR *PresentList(const GUID *Class, ULONG *Length)
{
    *Length = Class->Data1 == 0x11111111 ? ARRAYSIZE(Present1) : ARRAYSIZE(Present2);
    return Class->Data1 == 0x11111111 ? Present1 : Present2;
}

CONFIGRET WINAPI CM_Get_Device_Interface_List_SizeW(PULONG Length, LPGUID Class, DEVINSTID_W Device, ULONG Flags)
{
    HOST_CHECK(!Device && Flags == CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    PresentList(Class, Length);
    return CR_SUCCESS;
}

CONFIGRET WINAPI CM_Get_Device_Interface_ListW(LPGUID Class, DEVINSTID_W Device, PWSTR Buffer, ULONG Length, ULONG Flags)
{
    ULONG Needed;
    const WCHAR *List = PresentList(Class, &Needed);

    HOST_CHECK(!Device && Flags == CM_GET_DEVICE_INTERFACE_LIST_PRESENT && Length >= Needed);
    ListCalls++;
    if (SmallBuffers)
    {
        SmallBuffers--;
        return CR_BUFFER_SMALL;
    }
    memcpy(Buffer, List, Needed * sizeof(WCHAR));
    return CR_SUCCESS;
}

BOOL CreateDeviceInfo(struct DeviceInfoSet *List, LPCWSTR InstancePath, LPCGUID Class, struct DeviceInfo **Result)
{
    struct DeviceInfo *Device = calloc(1, sizeof(*Device) + 64 * sizeof(WCHAR));

    HOST_CHECK(List == &Set && wcslen(InstancePath) < 64);
    wcscpy(Device->Data, InstancePath);
    Device->instanceId = Device->Data;
    Device->ClassGuid = *Class;
    InitializeListHead(&Device->InterfaceListHead);
    *Result = Device;
    return TRUE;
}

static VOID Append(PCWSTR Text)
{
    size_t Length = strlen(Listing);

    while (*Text)
        Listing[Length++] = (char)*Text++;
    Listing[Length] = 0;
}

static VOID EmptySet(PCWSTR ClassFilter)
{
    while (!IsListEmpty(&Set.ListHead))
    {
        struct DeviceInfo *Device = CONTAINING_RECORD(RemoveHeadList(&Set.ListHead), struct DeviceInfo, ListEntry);

        while (!IsListEmpty(&Device->InterfaceListHead))
            DestroyDeviceInterface(CONTAINING_RECORD(RemoveHeadList(&Device->InterfaceListHead), struct DeviceInterface, ListEntry));
        free(Device);
    }
    memset(&Set.ClassGuid, 0, sizeof(Set.ClassGuid));
    if (ClassFilter)
        HOST_CHECK(ParseGuid(ClassFilter, &Set.ClassGuid));
    Listing[0] = 0;
}

static VOID CheckSet(const char *Name, LONG Error, LONG WantedError, const char *Wanted)
{
    PLIST_ENTRY Entry, Inner;

    for (Entry = Set.ListHead.Flink; Entry != &Set.ListHead; Entry = Entry->Flink)
    {
        struct DeviceInfo *Device = CONTAINING_RECORD(Entry, struct DeviceInfo, ListEntry);

        Append(Device->instanceId);
        Append(L"(");
        for (Inner = Device->InterfaceListHead.Flink; Inner != &Device->InterfaceListHead; Inner = Inner->Flink)
        {
            struct DeviceInterface *Interface = CONTAINING_RECORD(Inner, struct DeviceInterface, ListEntry);
            PCWSTR Reference = wcschr(Interface->SymbolicLink + 4, L'\\');

            HOST_CHECK(Interface->DeviceInfo == Device);
            Append(Interface->Flags & SPINT_ACTIVE ? L"+" : L"-");
            if (Reference && wcslen(Reference) > 200)
                Append(L"long");
            else if (Reference)
                Append(Reference + 1);
        }
        Append(L") ");
    }
    HOST_CHECK_MSG(Error == WantedError, "%s: error %d", Name, (int)Error);
    HOST_CHECK_MSG(!strcmp(Listing, Wanted), "%s: listed '%s'", Name, Listing);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %u keys left open", Name, OpenKeys);
    OpenKeys = 0;
}

int main(void)
{
    GUID Class1, Class2, Unknown = { 0x55555555 };
    PWSTR List;
    LONG Error;

    InitializeListHead(&Set.ListHead);
    Set.HKLM = (HKEY)(ULONG_PTR)MACHINE;
    HOST_CHECK(ParseGuid(FIRST, &Class1) && ParseGuid(SECOND, &Class2));

    EmptySet(NULL);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class1, NULL, FALSE);
    CheckSet("all interfaces", Error, ERROR_SUCCESS, "HID\\A\\1(+-off) hid\\b\\1(+) ");
    EmptySet(NULL);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class1, NULL, TRUE);
    CheckSet("present interfaces", Error, ERROR_SUCCESS, "hid\\b\\1(+) HID\\A\\1(+) ");
    EmptySet(NULL);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class1, L"HID\\B\\1", FALSE);
    CheckSet("one device", Error, ERROR_SUCCESS, "hid\\b\\1(+) ");
    EmptySet(SOUND);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class1, NULL, FALSE);
    CheckSet("other device class", Error, ERROR_SUCCESS, "");
    EmptySet(MOUSE);
    Error = SETUP_CreateAllInterfaceLists(&Set, NULL, NULL, FALSE);
    CheckSet("every interface class", Error, ERROR_SUCCESS, "HID\\A\\1(+-off) hid\\b\\1(+) ");
    EmptySet(NULL);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Unknown, NULL, FALSE);
    CheckSet("unknown interface class", Error, ERROR_SUCCESS, "");
    EmptySet(NULL);
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class2, NULL, TRUE);
    CheckSet("long path", Error, ERROR_SUCCESS, "HDA\\S\\1(+long) ");

    EmptySet(NULL);
    Nodes[ARRAYSIZE(Nodes) - 1].Type = REG_DWORD;
    Error = SETUP_CreateInterfaceList(&Set, NULL, &Class2, NULL, FALSE);
    CheckSet("path of a wrong type", Error, ERROR_GEN_FAILURE, "");
    Nodes[ARRAYSIZE(Nodes) - 1].Type = REG_SZ;

    ListCalls = 0;
    SmallBuffers = 1;
    List = SETUP_GetPresentInterfaces(&Class1);
    HOST_CHECK_MSG(List && !memcmp(List, Present1, sizeof(Present1)), "list that grew: %p after %u calls", List, ListCalls);
    HOST_CHECK(SETUP_IsInterfacePresent(List ? List : Present1, L"\\\\?\\HID#A#1#" FIRST));
    HOST_CHECK(!SETUP_IsInterfacePresent(List ? List : Present1, L"\\\\?\\HID#C#1#" FIRST));
    HOST_CHECK(!SETUP_IsInterfacePresent(List ? List : Present1, L"\\\\?"));
    HOST_CHECK(!SETUP_IsInterfacePresent(NULL, L"\\\\?\\HID#A#1#" FIRST));
    HeapFree(GetProcessHeap(), 0, List);
    EmptySet(NULL);
    return HOST_CHECK_DONE();
}
