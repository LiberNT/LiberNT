/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Offers the applications of a package to the shell for file types and protocols
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <bcrypt.h>
#define NTOS_MODE_USER
#include <ndk/cmfuncs.h>
#include <ndk/rtlfuncs.h>

#define PACKAGES_KEY L"Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages"
#define REGISTERED_KEY L"Software\\RegisteredApplications"
#define FILE_LIST L"FileAssociations"
#define PROTOCOL_LIST L"URLAssociations"
#define FILE_HANDLER L"{BFEC0C93-0B7D-4F2C-B09C-AFFFC4BDAE78}"
#define PROTOCOL_HANDLER L"{A56A841F-E974-45C1-8001-7E3F8A085917}"
#define PROG_ID_PREFIX L"AppX"
#define PROG_ID_SIZE 37
#define KEY_PATH_SIZE 512
/* Far more than packages need; the service holds its lock while it walks what the user can add to */
#define MAX_STEPS 16384

/* Everything here lies where the user can put links, so it is only touched while impersonating the user */
typedef struct _USER_KEYS
{
    HKEY User;
    HKEY Classes;
    HKEY Packages;
    ULONG Steps;
} USER_KEYS, *PUSER_KEYS;

static
LONG
MakeProgId(
    _In_ PCWSTR Owner,
    _In_ PCWSTR Kind,
    _In_ PCWSTR Name,
    _Out_writes_(PROG_ID_SIZE) PWSTR ProgId)
{
    static const WCHAR Digits[] = L"0123456789abcdefghjkmnpqrstvwxyz";
    WCHAR Text[KEY_PATH_SIZE];
    BYTE Hash[APPX_HASH_SIZE];
    ULONG Index, Bit;

    if (FAILED(StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s\\%s\\%s", Owner, Kind, Name)))
        return ERROR_FILENAME_EXCED_RANGE;
    _wcslwr(Text);
    if (!NT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (PUCHAR)Text, wcslen(Text) * sizeof(WCHAR), Hash, sizeof(Hash))))
        return ERROR_GEN_FAILURE;

    StringCchCopyW(ProgId, PROG_ID_SIZE, PROG_ID_PREFIX);
    for (Index = 0; Index < PROG_ID_SIZE - ARRAYSIZE(PROG_ID_PREFIX); Index++)
    {
        Bit = Index * 5;
        ProgId[ARRAYSIZE(PROG_ID_PREFIX) - 1 + Index] = Digits[((Hash[Bit / 8] << 8 | Hash[Bit / 8 + 1]) >> (11 - Bit % 8)) & 31];
    }
    ProgId[PROG_ID_SIZE - 1] = UNICODE_NULL;
    return ERROR_SUCCESS;
}

static
LONG
SetText(
    _In_ HKEY Key,
    _In_ PCWSTR Path,
    _In_opt_ PCWSTR Value,
    _In_ PCWSTR Text)
{
    return RegSetKeyValueW(Key, Path, Value, REG_SZ, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
}

static
LONG
SetProgIdText(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR ProgId,
    _In_ PCWSTR Child,
    _In_opt_ PCWSTR Value,
    _In_ PCWSTR Text)
{
    WCHAR Path[KEY_PATH_SIZE];

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s%s", ProgId, Child)))
        return ERROR_FILENAME_EXCED_RANGE;
    return SetText(Keys->Classes, Path, Value, Text);
}

static
BOOL
TakeStep(
    _Inout_ PUSER_KEYS Keys)
{
    return Keys->Steps < MAX_STEPS && ++Keys->Steps;
}

/* RegDeleteTreeW follows links, which can lead back to where they are */
static
LONG
DeleteTree(
    _Inout_ PUSER_KEYS Keys,
    _In_ HKEY Parent,
    _In_ PCWSTR Name)
{
    const REGSAM Access = DELETE | KEY_ENUMERATE_SUB_KEYS;
    WCHAR Child[256];
    HKEY Key, Next;
    DWORD Size;
    BOOL IsRoot;
    LONG Error;

    while (TakeStep(Keys))
    {
        Error = RegOpenKeyExW(Parent, Name, REG_OPTION_OPEN_LINK, Access, &Key);
        if (Error != ERROR_SUCCESS)
            return Error;
        for (IsRoot = TRUE;; IsRoot = FALSE)
        {
            if (!TakeStep(Keys))
            {
                Error = ERROR_BUSY;
                break;
            }
            Size = ARRAYSIZE(Child);
            Error = RegEnumKeyExW(Key, 0, Child, &Size, NULL, NULL, NULL, NULL);
            if (Error != ERROR_SUCCESS)
                break;
            Error = RegOpenKeyExW(Key, Child, REG_OPTION_OPEN_LINK, Access, &Next);
            if (Error != ERROR_SUCCESS)
                break;
            RegCloseKey(Key);
            Key = Next;
        }
        if (Error == ERROR_NO_MORE_ITEMS)
            Error = RtlNtStatusToDosError(NtDeleteKey(Key));
        RegCloseKey(Key);
        if (Error != ERROR_SUCCESS || IsRoot)
            return Error;
    }
    return ERROR_BUSY;
}

static
LONG
OpenKeys(
    _Out_ PUSER_KEYS Keys)
{
    LONG Error;

    ZeroMemory(Keys, sizeof(*Keys));
    Error = RegOpenCurrentUser(KEY_READ | KEY_WRITE, &Keys->User);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegCreateKeyExW(Keys->User, L"Software\\Classes", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, NULL,
                                &Keys->Classes, NULL);
    }
    if (Error == ERROR_SUCCESS)
    {
        Error = RegCreateKeyExW(Keys->Classes, PACKAGES_KEY, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, NULL,
                                &Keys->Packages, NULL);
    }
    return Error;
}

static
VOID
CloseKeys(
    _Inout_ PUSER_KEYS Keys)
{
    if (Keys->Packages)
        RegCloseKey(Keys->Packages);
    if (Keys->Classes)
        RegCloseKey(Keys->Classes);
    if (Keys->User)
        RegCloseKey(Keys->User);
}

/* TODO: texts that come from the resources of the package */
static
BOOL
IsResource(
    _In_ PCWSTR Text)
{
    return !_wcsnicmp(Text, L"ms-resource:", 12);
}

static
PCWSTR
DisplayName(
    _In_ const APPX_MANIFEST *Manifest,
    _In_ const APPX_APPLICATION *Application)
{
    if (Application->DisplayName[0] && !IsResource(Application->DisplayName))
        return Application->DisplayName;
    return IsResource(Manifest->DisplayName) ? Application->Id : Manifest->DisplayName;
}

static
LONG
WriteProgId(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR ProgId,
    _In_ PCWSTR ModelId,
    _In_ PCWSTR FullName,
    _In_ PCWSTR Folder,
    _In_ const APPX_MANIFEST *Manifest,
    _In_ const APPX_ASSOCIATION *Association)
{
    const APPX_APPLICATION *Application = &Manifest->Applications[Association->Application];
    PCWSTR Name = DisplayName(Manifest, Application);
    SIZE_T Size = wcslen(Folder) + wcslen(Application->Executable) + 6;
    PWSTR Icon, Slash;
    LONG Error;

    Error = DeleteTree(Keys, Keys->Classes, ProgId);
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
        return Error;
    /* TODO: the logos of the package, which are pictures the shell cannot show as icons yet */
    Icon = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (!Icon)
        return ERROR_NOT_ENOUGH_MEMORY;
    StringCchPrintfW(Icon, Size, L"\"%s\\%s\",0", Folder, Application->Executable);
    for (Slash = Icon; (Slash = wcschr(Slash, L'/')); *Slash = L'\\')
        ;

    Error = SetProgIdText(Keys, ProgId, L"\\Shell\\open", L"PackageId", FullName);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, L"\\Shell\\open", L"AppUserModelID", ModelId);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, L"\\Shell\\open", L"ContractId", Association->IsProtocol ? L"Windows.Protocol" : L"Windows.File");
    if (Error == ERROR_SUCCESS && Association->Parameters[0])
        Error = SetProgIdText(Keys, ProgId, L"\\Shell\\open", L"Parameters", Association->Parameters);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, L"\\Application", L"ApplicationName", Name);
    if (Error == ERROR_SUCCESS && !IsResource(Manifest->PublisherDisplayName))
        Error = SetProgIdText(Keys, ProgId, L"\\Application", L"ApplicationCompany", Manifest->PublisherDisplayName);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, L"\\Application", L"AppUserModelID", ModelId);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, L"\\DefaultIcon", NULL, Icon);
    if (Error == ERROR_SUCCESS)
        Error = SetProgIdText(Keys, ProgId, Association->IsProtocol ? L"" : L"\\Shell", NULL, Association->IsProtocol ? Name : L"open");
    if (Error == ERROR_SUCCESS)
    {
        Error = SetProgIdText(Keys, ProgId, L"\\Shell\\open\\command", L"DelegateExecute",
                              Association->IsProtocol ? PROTOCOL_HANDLER : FILE_HANDLER);
    }
    AppxIndexFree(Icon);
    return Error;
}

static
LONG
OfferProgId(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR ProgId,
    _In_ const APPX_ASSOCIATION *Association)
{
    WCHAR Text[APPX_ASSOCIATION_NAME_SIZE + ARRAYSIZE(L"\\OpenWithProgids")];
    LONG Error;

    if (!Association->IsProtocol)
    {
        StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s\\OpenWithProgids", Association->Name);
        return RegSetKeyValueW(Keys->Classes, Text, ProgId, REG_NONE, NULL, 0);
    }
    Error = RegGetValueW(Keys->Classes, Association->Name, L"URL Protocol", RRF_RT_ANY, NULL, NULL, NULL);
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"URL:%s", Association->Name);
    Error = SetText(Keys->Classes, Association->Name, NULL, Text);
    return Error == ERROR_SUCCESS ? SetText(Keys->Classes, Association->Name, L"URL Protocol", L"") : Error;
}

static
LONG
RegisterAssociation(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR Family,
    _In_ PCWSTR FullName,
    _In_ PCWSTR Folder,
    _In_ const APPX_MANIFEST *Manifest,
    _In_ const APPX_ASSOCIATION *Association,
    _In_opt_ const APPX_ASSOCIATION *Previous)
{
    const APPX_APPLICATION *Application = &Manifest->Applications[Association->Application];
    WCHAR ModelId[APPX_FAMILY_NAME_SIZE + APPX_APPLICATION_ID_SIZE], ProgId[PROG_ID_SIZE], Registered[PROG_ID_SIZE];
    WCHAR Capabilities[KEY_PATH_SIZE], Path[KEY_PATH_SIZE], Owner[KEY_PATH_SIZE];
    LONG Error;

    if (FAILED(StringCchPrintfW(ModelId, ARRAYSIZE(ModelId), L"%s!%s", Family, Application->Id)) ||
        FAILED(StringCchPrintfW(Capabilities, ARRAYSIZE(Capabilities), L"Software\\Classes\\" PACKAGES_KEY L"\\%s\\%s\\Capabilities",
                                FullName, Application->Id)) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s\\Capabilities", FullName, Application->Id)) ||
        FAILED(StringCchPrintfW(Owner, ARRAYSIZE(Owner), L"%s\\%s", ModelId, Manifest->ResourceId)))
    {
        return ERROR_FILENAME_EXCED_RANGE;
    }
    Error = MakeProgId(Owner, Association->IsProtocol ? PROTOCOL_LIST : FILE_LIST,
                       Association->IsProtocol ? Association->Name : Association->Group, ProgId);
    if (Error == ERROR_SUCCESS)
        Error = MakeProgId(FullName, Application->Id, L"", Registered);
    if (Error == ERROR_SUCCESS)
        Error = SetText(Keys->Packages, Path, L"ApplicationName", DisplayName(Manifest, Application));
    /* The removal finds everything through this list, so it comes first */
    if (Error == ERROR_SUCCESS && FAILED(StringCchCatW(Path, ARRAYSIZE(Path), Association->IsProtocol ? L"\\" PROTOCOL_LIST : L"\\" FILE_LIST)))
        Error = ERROR_FILENAME_EXCED_RANGE;
    if (Error == ERROR_SUCCESS)
        Error = SetText(Keys->Packages, Path, Association->Name, ProgId);
    if (Error == ERROR_SUCCESS)
        Error = SetText(Keys->User, REGISTERED_KEY, Registered, Capabilities);
    if (Error == ERROR_SUCCESS &&
        (Association->IsProtocol || !Previous || Previous->IsProtocol || Previous->Application != Association->Application ||
         wcscmp(Previous->Group, Association->Group) || wcscmp(Previous->Parameters, Association->Parameters)))
    {
        Error = WriteProgId(Keys, ProgId, ModelId, FullName, Folder, Manifest, Association);
    }
    return Error == ERROR_SUCCESS ? OfferProgId(Keys, ProgId, Association) : Error;
}

static
BOOL
IsKept(
    _In_ PUSER_KEYS Keys,
    _In_opt_ PCWSTR Successor,
    _In_ PCWSTR Application,
    _In_ PCWSTR Type,
    _In_ PCWSTR ProgId)
{
    WCHAR Path[KEY_PATH_SIZE], Text[PROG_ID_SIZE];
    DWORD Size = sizeof(Text);

    return Successor &&
           SUCCEEDED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s\\Capabilities\\" FILE_LIST, Successor, Application)) &&
           RegGetValueW(Keys->Packages, Path, Type, RRF_RT_REG_SZ, NULL, Text, &Size) == ERROR_SUCCESS && !wcscmp(Text, ProgId);
}

static
VOID
RemoveProgId(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR ProgId,
    _In_ PCWSTR FullName)
{
    WCHAR Path[KEY_PATH_SIZE], Owner[APPX_FULL_NAME_SIZE];
    DWORD Size = sizeof(Owner);

    if (wcsncmp(ProgId, PROG_ID_PREFIX, ARRAYSIZE(PROG_ID_PREFIX) - 1) || wcschr(ProgId, L'\\'))
        return;
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\Shell\\open", ProgId);
    if (RegGetValueW(Keys->Classes, Path, L"PackageId", RRF_RT_REG_SZ, NULL, Owner, &Size) == ERROR_SUCCESS &&
        _wcsicmp(Owner, FullName))
    {
        return;
    }
    DeleteTree(Keys, Keys->Classes, ProgId);
}

static
VOID
RemoveList(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR FullName,
    _In_opt_ PCWSTR Successor,
    _In_ PCWSTR Application,
    _In_ BOOL IsProtocol)
{
    WCHAR Path[KEY_PATH_SIZE], Name[APPX_ASSOCIATION_NAME_SIZE], ProgId[PROG_ID_SIZE];
    DWORD Index, NameSize, Size;
    HKEY List;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s\\Capabilities\\%s", FullName, Application,
                                IsProtocol ? PROTOCOL_LIST : FILE_LIST)) ||
        RegOpenKeyExW(Keys->Packages, Path, 0, KEY_READ, &List) != ERROR_SUCCESS)
    {
        return;
    }
    for (Index = 0; TakeStep(Keys); Index++)
    {
        NameSize = ARRAYSIZE(Name);
        Size = RegEnumValueW(List, Index, Name, &NameSize, NULL, NULL, NULL, NULL);
        if (Size == ERROR_MORE_DATA)
            continue;
        if (Size != ERROR_SUCCESS)
            break;
        Size = sizeof(ProgId);
        if (RegGetValueW(List, NULL, Name, RRF_RT_REG_SZ, NULL, ProgId, &Size) != ERROR_SUCCESS)
            continue;
        if (!IsProtocol && !IsKept(Keys, Successor, Application, Name, ProgId))
        {
            StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\OpenWithProgids", Name);
            RegDeleteKeyValueW(Keys->Classes, Path, ProgId);
        }
        RemoveProgId(Keys, ProgId, FullName);
    }
    RegCloseKey(List);
}

static
LONG
RemovePackage(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR FullName,
    _In_opt_ PCWSTR Successor)
{
    WCHAR Application[APPX_APPLICATION_ID_SIZE], Registered[PROG_ID_SIZE];
    DWORD Index, Size;
    HKEY Package;
    LONG Error;

    Error = RegOpenKeyExW(Keys->Packages, FullName, REG_OPTION_OPEN_LINK, KEY_READ, &Package);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    for (Index = 0; TakeStep(Keys); Index++)
    {
        Size = ARRAYSIZE(Application);
        Error = RegEnumKeyExW(Package, Index, Application, &Size, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        RemoveList(Keys, FullName, Successor, Application, FALSE);
        RemoveList(Keys, FullName, Successor, Application, TRUE);
        if (MakeProgId(FullName, Application, L"", Registered) == ERROR_SUCCESS)
            RegDeleteKeyValueW(Keys->User, REGISTERED_KEY, Registered);
    }
    RegCloseKey(Package);
    return DeleteTree(Keys, Keys->Packages, FullName);
}

static
VOID
RemoveOthers(
    _In_ PUSER_KEYS Keys,
    _In_ PCWSTR FullName)
{
    WCHAR Other[APPX_FULL_NAME_SIZE], OtherFamily[APPX_FAMILY_NAME_SIZE];
    DWORD Count, Size;

    if (RegQueryInfoKeyW(Keys->Packages, NULL, NULL, NULL, &Count, NULL, NULL, NULL, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
        return;
    while (Count-- && TakeStep(Keys))
    {
        Size = ARRAYSIZE(Other);
        if (RegEnumKeyExW(Keys->Packages, Count, Other, &Size, NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
            AppxNameFamily(Other, OtherFamily) && AppxNameSameSlot(Other, FullName) && _wcsicmp(Other, FullName))
        {
            RemovePackage(Keys, Other, FullName);
        }
    }
}

/* TODO: tell the shell of the user, which shows old icons and types until it looks again */
LONG
AppxExtensionsRegister(
    _In_ HANDLE Token,
    _In_ PCWSTR FullName,
    _In_ PCWSTR Folder,
    _In_ const APPX_MANIFEST *Manifest)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    const APPX_ASSOCIATION *Association, *Previous = NULL;
    USER_KEYS Keys;
    LONG Error;

    if (!AppxNameFamily(FullName, Family))
        return ERROR_INVALID_NAME;
    if (!ImpersonateLoggedOnUser(Token))
        return GetLastError();
    Error = OpenKeys(&Keys);
    for (Association = Manifest->Associations; Association && Error == ERROR_SUCCESS; Association = Association->Next)
    {
        Error = RegisterAssociation(&Keys, Family, FullName, Folder, Manifest, Association, Previous);
        Previous = Association;
    }
    if (Error == ERROR_SUCCESS)
        RemoveOthers(&Keys, FullName);
    CloseKeys(&Keys);
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    return Error;
}

LONG
AppxExtensionsRemove(
    _In_ HANDLE Token,
    _In_ PCWSTR FullName)
{
    USER_KEYS Keys;
    LONG Error;

    if (!ImpersonateLoggedOnUser(Token))
        return GetLastError();
    Error = OpenKeys(&Keys);
    if (Error == ERROR_SUCCESS)
        Error = RemovePackage(&Keys, FullName, NULL);
    CloseKeys(&Keys);
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    return Error;
}
