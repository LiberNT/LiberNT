/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A component installed through INetCfg is registered, its services are started and nothing is left open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include "dll/win32/netcfgx/netinstall.c"

#define OWN_DELETE_TREE
#define CLASS ((HKEY)(ULONG_PTR)0x901)
#define INSTANCE ((HKEY)(ULONG_PTR)0x902)

static BOOL ClassOpen, InstanceOpen;

static BOOL
CloseOwnKey(HKEY Key)
{
    if (Key != CLASS && Key != INSTANCE)
        return FALSE;
    *(Key == CLASS ? &ClassOpen : &InstanceOpen) = FALSE;
    return TRUE;
}

#include "network_component.h"
#include <sys/wait.h>
#include <unistd.h>

#define MANAGER ((SC_HANDLE)(ULONG_PTR)0x700)
#define SERVICE(i) ((SC_HANDLE)(ULONG_PTR)(0x800 + (i)))
#define NONE 9

static const PCWSTR ServiceNames[] = { L"Proto", L"ProtoHelper", L"Bystander" };
static const WCHAR ProtoServices[] = L"Proto\0ProtoHelper\0";
static const WCHAR MissingServices[] = L"Unknown\0ProtoHelper\0";

static const WCHAR *CoServices;
static DWORD CoServicesSize;
static LONG Managers, ServicesOpen;
static ULONG Started[ARRAYSIZE(ServiceNames)];
static BOOL ManagerFails;
static ULONG StartFails;
static DWORD StartError;
static PCWSTR InfPath, InfSection;
static LONG OpenFails, DeleteFails;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...) { return 0; }

LONG WINAPI
RegOpenKeyExW(HKEY Root, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Key)
{
    if (Root == HKEY_LOCAL_MACHINE)
        HOST_CHECK(!_wcsicmp(SubKey, NETWORK_KEY CLASS_GUID));
    else
        HOST_CHECK(Root == CLASS && ClassOpen && !wcscmp(SubKey, FILTER_INSTANCE));
    if (OpenFails != ERROR_SUCCESS && Root == CLASS)
        return OpenFails;
    *(Root == CLASS ? &InstanceOpen : &ClassOpen) = TRUE;
    *Key = Root == CLASS ? INSTANCE : CLASS;
    return ERROR_SUCCESS;
}

LONG WINAPI
RegDeleteTreeW(HKEY Key, LPCWSTR SubKey)
{
    HOST_CHECK(DeletedTree[0] == 0 && !InstanceOpen);
    if (Key == CLASS)
        HOST_CHECK(ClassOpen && !wcscmp(SubKey, FILTER_INSTANCE));
    else
        HOST_CHECK(Key == HKEY_LOCAL_MACHINE && KeysOpen == 0);
    wcscpy(DeletedTree, SubKey);
    return DeleteFails;
}

/* The values that the INF file puts below the instance key are there once its section is installed */
static const GUID Transport = { 0x4d36e975, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

INT WINAPI
StringFromGUID2(REFGUID Id, LPOLESTR Text, INT Length)
{
    HOST_CHECK(!memcmp(Id, &Transport, sizeof(*Id)) && Length >= (INT)ARRAYSIZE(CLASS_GUID));
    wcscpy(Text, CLASS_GUID);
    return ARRAYSIZE(CLASS_GUID);
}

static LONG
GetInstanceText(PCWSTR Text, PVOID Data, LPDWORD Size)
{
    DWORD Room = *Size;

    if (Text == NULL)
        return ERROR_FILE_NOT_FOUND;
    *Size = (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR));
    if (Room < *Size)
        return ERROR_MORE_DATA;
    memcpy(Data, Text, *Size);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    DWORD Room = *Size;

    if (Key == INSTANCE)
    {
        HOST_CHECK(SubKey == NULL && Flags == RRF_RT_REG_SZ && InstanceOpen);
        return GetInstanceText(!wcscmp(Name, L"InfPath") ? InfPath : !wcscmp(Name, L"InfSection") ? InfSection : NULL, Data, Size);
    }
    HOST_CHECK(KeyIndex(Key) == 0 && InstallCount == 1);
    HOST_CHECK(!wcscmp(SubKey, L"Ndi") && !wcscmp(Name, L"CoServices") && Flags == RRF_RT_REG_MULTI_SZ);
    if (CoServices == NULL)
        return ERROR_FILE_NOT_FOUND;
    *Size = CoServicesSize;
    if (Data == NULL)
        return ERROR_SUCCESS;
    if (Room < CoServicesSize)
        return ERROR_MORE_DATA;
    memcpy(Data, CoServices, CoServicesSize);
    return ERROR_SUCCESS;
}

SC_HANDLE WINAPI
OpenSCManagerW(LPCWSTR Machine, LPCWSTR Database, DWORD Access)
{
    HOST_CHECK(Machine == NULL && Database == NULL && (Access & SC_MANAGER_CONNECT));
    if (ManagerFails)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Managers++;
    return MANAGER;
}

SC_HANDLE WINAPI
OpenServiceW(SC_HANDLE Manager, LPCWSTR Name, DWORD Access)
{
    ULONG Index;

    HOST_CHECK(Manager == MANAGER && Managers == 1 && Access == SERVICE_START);
    for (Index = 0; Index < ARRAYSIZE(ServiceNames); Index++)
    {
        if (!_wcsicmp(Name, ServiceNames[Index]))
        {
            ServicesOpen++;
            return SERVICE(Index);
        }
    }
    SetLastError(ERROR_SERVICE_DOES_NOT_EXIST);
    return NULL;
}

BOOL WINAPI
StartServiceW(SC_HANDLE Service, DWORD Count, LPCWSTR *Arguments)
{
    ULONG Index = (ULONG)((ULONG_PTR)Service - 0x800);

    HOST_CHECK(Index < ARRAYSIZE(ServiceNames) && Count == 0 && Arguments == NULL && ServicesOpen == 1);
    HOST_CHECK(OnlineServices[0] != 0);
    Started[Index]++;
    if (Index != StartFails)
        return TRUE;
    SetLastError(StartError);
    return FALSE;
}

BOOL WINAPI
CloseServiceHandle(SC_HANDLE Handle)
{
    if (Handle == MANAGER)
        Managers--;
    else
        ServicesOpen--;
    return TRUE;
}

static BOOL
Install(PCWSTR ComponentId)
{
    BOOL Result;

    ResetFakes();
    ZeroMemory(Started, sizeof(Started));
    Managers = ServicesOpen = 0;
    Result = InstallNetworkComponent(ComponentId);
    CheckAllReleased();
    HOST_CHECK(Managers == 0 && ServicesOpen == 0);
    return Result;
}

static VOID
SetCoServices(const WCHAR *Names, DWORD Size)
{
    CoServices = Names;
    CoServicesSize = Size;
}

static VOID
CheckStarted(ULONG Proto, ULONG Helper)
{
    HOST_CHECK_MSG(Started[0] == Proto && Started[1] == Helper && Started[2] == 0, "started %u, %u and %u times", Started[0],
                   Started[1], Started[2]);
}

static VOID
Registered(VOID)
{
    HOST_CHECK(Install(L"protocol_id"));
    HOST_CHECK(KeysCreated == 1 && InstallCount == 1 && ValueCount == 5);
    HOST_CHECK(!wcscmp(OnlineServices, L"Protocol.Install.Services"));
    HOST_CHECK(!wcscmp(KeyPath[0], NETWORK_KEY CLASS_GUID L"\\{" INSTANCE_ID L"}"));
    CheckNumber(0, L"Characteristics", 0xA0);
    CHECK_TEXT(0, L"Description", L"A protocol");
    CHECK_TEXT(0, L"InfPath", L"component.inf");
    CHECK_TEXT(0, L"InfSection", L"Protocol.Install");
    CheckStarted(0, 0);
}

static VOID
ServicesStarted(VOID)
{
    SetCoServices(ProtoServices, sizeof(ProtoServices));
    HOST_CHECK(Install(L"PROTOCOL_ID"));
    CheckInstanceKey();
    CheckStarted(1, 1);
}

static VOID
ServiceDoesNotStart(VOID)
{
    SetCoServices(ProtoServices, sizeof(ProtoServices));
    StartFails = 0;
    StartError = ERROR_SERVICE_ALREADY_RUNNING;
    HOST_CHECK(Install(L"PROTOCOL_ID"));
    CheckStarted(1, 1);
    StartError = ERROR_SERVICE_DISABLED;
    HOST_CHECK(Install(L"PROTOCOL_ID"));
    CheckStarted(1, 1);
}

static VOID
ServiceMissing(VOID)
{
    SetCoServices(MissingServices, sizeof(MissingServices));
    HOST_CHECK(Install(L"PROTOCOL_ID"));
    CheckStarted(0, 1);
}

static VOID
NoManager(VOID)
{
    SetCoServices(ProtoServices, sizeof(ProtoServices));
    ManagerFails = TRUE;
    HOST_CHECK(Install(L"PROTOCOL_ID"));
    CheckStarted(0, 0);
}

static VOID
Fails(DWORD Error, ULONG Keys)
{
    SetCoServices(ProtoServices, sizeof(ProtoServices));
    HOST_CHECK(!Install(L"PROTOCOL_ID"));
    HOST_CHECK_MSG(GetLastError() == Error, "error %u, expected %u", GetLastError(), Error);
    HOST_CHECK(KeysCreated == Keys && OnlineServices[0] == 0);
    CheckDeleted(Keys);
    CheckStarted(0, 0);
}

static VOID NoIdentifier(VOID) { Fail.UuidCreate = RPC_S_UUID_NO_ADDRESS; Fails(RPC_S_UUID_NO_ADDRESS, 0); }
static VOID NoIdentifierText(VOID) { Fail.UuidToString = RPC_S_OUT_OF_MEMORY; Fails(RPC_S_OUT_OF_MEMORY, 0); }
static VOID NoKey(VOID) { Fail.CreateKey = ERROR_ACCESS_DENIED; Fails(ERROR_ACCESS_DENIED, 0); }
static VOID NoSection(VOID) { Fail.InstallSection = ERROR_BAD_ENVIRONMENT; Fails(ERROR_BAD_ENVIRONMENT, 1); }

static VOID
NoValue(VOID)
{
    Fail.SetValue = ERROR_NO_SYSTEM_RESOURCES;
    for (Fail.SetValueAt = 0; Fail.SetValueAt < 5; Fail.SetValueAt++)
        Fails(ERROR_NO_SYSTEM_RESOURCES, 1);
}

static VOID
Unknown(VOID)
{
    HOST_CHECK(!Install(L"UNKNOWN_ID") && GetLastError() == ERROR_NO_MORE_FILES && KeysCreated == 0);
}

static VOID
LaterManufacturer(VOID)
{
    HOST_CHECK(Install(L"LATE_ID"));
    HOST_CHECK(!wcscmp(Installed[0], L"Late.Install") && !wcscmp(OnlineServices, L"Late.Install.Services"));
}

static VOID
NoClass(VOID)
{
    HOST_CHECK(!Install(L"NO_CLASS_ID") && GetLastError() == ERROR_NO_ASSOCIATED_CLASS && KeysCreated == 0);
}

static VOID
LongSection(VOID)
{
    HOST_CHECK(Install(L"LONG_ID"));
    HOST_CHECK(!wcscmp(Installed[0], LONG_SECTION) && !wcscmp(OnlineServices, LONG_SECTION L".Services"));
}

static BOOL
Remove(PCWSTR Path, PCWSTR Section)
{
    COMPONENT Component;
    BOOL Result;

    ResetFakes();
    ZeroMemory(&Component, sizeof(Component));
    Component.ClassGuid = Transport;
    Component.Texts[TextInstance] = (PWSTR)FILTER_INSTANCE;
    InfPath = Path;
    InfSection = Section;
    Result = RemoveNetworkComponent(&Component);
    CheckAllReleased();
    HOST_CHECK(!ClassOpen && !InstanceOpen);
    return Result;
}

static VOID
Removed(VOID)
{
    HOST_CHECK(Remove(L"remove.inf", L"Filter.Install"));
    HOST_CHECK(InstallCount == 1 && !wcscmp(Installed[0], L"Filter.Install.Remove"));
    HOST_CHECK(InstallFlags[0] == SPINST_REGISTRY && InstallKeys[0] == INSTANCE);
    HOST_CHECK(!wcscmp(OnlineServices, L"Filter.Install.Remove.Services"));
    HOST_CHECK(!wcscmp(DeletedTree, FILTER_INSTANCE));
}

static VOID
NothingToTakeBack(VOID)
{
    HOST_CHECK(Remove(L"component.inf", L"Protocol.Install"));
    HOST_CHECK(InstallCount == 0 && OnlineServices[0] == 0 && !wcscmp(DeletedTree, FILTER_INSTANCE));
}

static VOID
NotRemoved(DWORD Error)
{
    HOST_CHECK_MSG(GetLastError() == Error, "error %u, expected %u", GetLastError(), Error);
    HOST_CHECK(DeletedTree[0] == 0 && OnlineServices[0] == 0);
}

static VOID
RemovalFails(VOID)
{
    HOST_CHECK(!Remove(NULL, L"Filter.Install"));
    NotRemoved(ERROR_FILE_NOT_FOUND);
    HOST_CHECK(!Remove(L"remove.inf", NULL));
    NotRemoved(ERROR_FILE_NOT_FOUND);
    HOST_CHECK(!Remove(L"gone.inf", L"Filter.Install"));
    NotRemoved(ERROR_FILE_NOT_FOUND);
    Fail.InstallSection = ERROR_BAD_ENVIRONMENT;
    HOST_CHECK(!Remove(L"remove.inf", L"Filter.Install"));
    NotRemoved(ERROR_BAD_ENVIRONMENT);
    Fail.InstallSection = ERROR_SUCCESS;
    OpenFails = ERROR_ACCESS_DENIED;
    HOST_CHECK(!Remove(L"remove.inf", L"Filter.Install"));
    NotRemoved(ERROR_ACCESS_DENIED);
    OpenFails = ERROR_SUCCESS;
    DeleteFails = ERROR_KEY_DELETED;
    HOST_CHECK(!Remove(L"remove.inf", L"Filter.Install") && GetLastError() == ERROR_KEY_DELETED);
}

static const struct
{
    const char *Name;
    VOID (*Run)(VOID);
} Cases[] =
{
    { "component is registered", Registered }, { "services are started", ServicesStarted },
    { "service does not start", ServiceDoesNotStart }, { "service is missing", ServiceMissing },
    { "no service manager", NoManager }, { "no identifier", NoIdentifier }, { "no identifier text", NoIdentifierText },
    { "no key", NoKey }, { "no value", NoValue }, { "section fails", NoSection }, { "unknown component", Unknown },
    { "later manufacturer", LaterManufacturer }, { "no class", NoClass }, { "long section name", LongSection },
    { "removed", Removed }, { "nothing to take back", NothingToTakeBack }, { "removal fails", RemovalFails },
};

int
main(void)
{
    int Status;
    pid_t Child;
    ULONG Index;

    StartFails = NONE;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            HostCheckFailures = 0;
            Cases[Index].Run();
            _exit(HostCheckFailures != 0);
        }
        HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s: status %x", Cases[Index].Name, Status);
    }
    return HOST_CHECK_DONE();
}
