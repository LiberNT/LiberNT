/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for listing the hardware profiles
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <ndk/rtlfuncs.h>

#define PROFILES L"SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\"
#define NAMED 9001
#define NAMELESS 9002
#define UNTOUCHED 0xcccccccc

typedef BOOL (WINAPI *GET_LIST)(PDWORD List, DWORD Size, PDWORD Required, PDWORD Active);
typedef BOOL (WINAPI *GET_LIST_EX)(PDWORD List, DWORD Size, PDWORD Required, PDWORD Active, PCVOID Machine, PVOID Reserved);

static const PCSTR Names[] = { "SetupDiGetHwProfileList", "SetupDiGetHwProfileListExA", "SetupDiGetHwProfileListExW" };
static FARPROC Functions[_countof(Names)];
static DWORD Profiles[32], ProfileCount, ActiveIndex;

static void
CheckList(ULONG Entry, DWORD Room, DWORD Size, DWORD Ask, PVOID Reserved, DWORD ExpectedError)
{
    DWORD List[_countof(Profiles) + 1], Required = UNTOUCHED, Active = UNTOUCHED, Error, Index;
    PDWORD Out = Room ? List : NULL, NeedOut = Ask & 1 ? &Required : NULL, ActiveOut = Ask & 2 ? &Active : NULL;
    BOOL Ret = -1, Listed = ExpectedError == ERROR_SUCCESS || ExpectedError == ERROR_INSUFFICIENT_BUFFER;

    memset(List, 0xcc, sizeof(List));
    SetLastError(0xdeadbeef);
    StartSeh()
        if (Entry)
            Ret = ((GET_LIST_EX)Functions[Entry])(Out, Size, NeedOut, ActiveOut, NULL, Reserved);
        else
            Ret = ((GET_LIST)Functions[Entry])(Out, Size, NeedOut, ActiveOut);
    EndSeh(STATUS_SUCCESS);
    Error = GetLastError();
    ok(Ret == (ExpectedError == ERROR_SUCCESS), "%s size %lu: returned %d\n", Names[Entry], Size, Ret);
    ok(Error == ExpectedError, "%s size %lu: error 0x%lx, expected 0x%lx\n", Names[Entry], Size, Error, ExpectedError);
    if (Ask & 1)
        ok(Required == (Listed ? ProfileCount : UNTOUCHED), "%s size %lu: required %lx\n", Names[Entry], Size, Required);
    if (!Listed)
        return;
    if (Ask & 2)
        ok(Active == ActiveIndex, "%s size %lu: active %lx, expected %lu\n", Names[Entry], Size, Active, ActiveIndex);
    for (Index = 0; Index < ProfileCount; ++Index)
    {
        DWORD Expected = Room && Index < Size ? Profiles[Index] : UNTOUCHED;

        ok(List[Index] == Expected, "%s size %lu: entry %lu is %lx, expected %lx\n", Names[Entry], Size, Index, List[Index], Expected);
    }
}

static void
CheckLists(void)
{
    ULONG Entry;

    for (Entry = 0; Entry < _countof(Names); ++Entry)
    {
        CheckList(Entry, TRUE, _countof(Profiles), 3, NULL, ERROR_SUCCESS);
        CheckList(Entry, TRUE, ProfileCount, 3, NULL, ERROR_SUCCESS);
        CheckList(Entry, TRUE, ProfileCount, 1, NULL, ERROR_SUCCESS);
        CheckList(Entry, TRUE, ProfileCount - 1, 3, NULL, ERROR_INSUFFICIENT_BUFFER);
        CheckList(Entry, FALSE, 0, 3, NULL, ERROR_INSUFFICIENT_BUFFER);
        CheckList(Entry, FALSE, ProfileCount, 3, NULL, ERROR_INVALID_PARAMETER);
        CheckList(Entry, TRUE, ProfileCount, 2, NULL, ERROR_INVALID_PARAMETER);
        if (Entry)
            CheckList(Entry, TRUE, ProfileCount, 3, &Entry, ERROR_INVALID_PARAMETER);
    }
}

static CONFIGRET
GetInfo(DWORD Index, PHWPROFILEINFO_W Info)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->HWPI_ulHWProfile = Info->HWPI_dwFlags = UNTOUCHED;
    return CM_Get_Hardware_Profile_InfoW(Index, Info, 0);
}

static BOOL
ReadProfiles(void)
{
    HWPROFILEINFO_W Current, Info;
    CONFIGRET Result;

    Result = GetInfo(MAXDWORD, &Current);
    ok(Result == CR_SUCCESS, "The current profile: %lu\n", Result);
    ActiveIndex = MAXDWORD;
    for (ProfileCount = 0; ProfileCount < _countof(Profiles); ++ProfileCount)
    {
        Result = GetInfo(ProfileCount, &Info);
        if (Result != CR_SUCCESS)
            break;
        ok(Info.HWPI_ulHWProfile != 0, "Profile %lu is the template\n", ProfileCount);
        ok(Info.HWPI_dwFlags == 0, "Profile %lu has flags %lx\n", ProfileCount, Info.HWPI_dwFlags);
        Profiles[ProfileCount] = Info.HWPI_ulHWProfile;
        if (Info.HWPI_ulHWProfile == Current.HWPI_ulHWProfile)
        {
            ActiveIndex = ProfileCount;
            ok(!wcscmp(Info.HWPI_szFriendlyName, Current.HWPI_szFriendlyName), "Current profile '%S' is listed as '%S'\n",
               Current.HWPI_szFriendlyName, Info.HWPI_szFriendlyName);
        }
    }
    ok(Result == CR_NO_MORE_HW_PROFILES, "Profile %lu: %lu\n", ProfileCount, Result);
    ok(Info.HWPI_ulHWProfile == 0, "No profile, but number %lx\n", Info.HWPI_ulHWProfile);
    ok(ActiveIndex != MAXDWORD, "The current profile %lu is not listed\n", Current.HWPI_ulHWProfile);
    return Result == CR_NO_MORE_HW_PROFILES && ActiveIndex != MAXDWORD;
}

static BOOL
AddProfile(DWORD Number, PCWSTR FriendlyName)
{
    static const DWORD Docked = 2;
    DWORD Disposition;
    WCHAR Path[128];
    LONG Error;
    HKEY Key;

    wsprintfW(Path, PROFILES L"%04lu", Number);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, &Disposition);
    ok(Error == ERROR_SUCCESS, "Creating profile %lu: %ld\n", Number, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    ok(Disposition == REG_CREATED_NEW_KEY, "Profile %lu was there before\n", Number);
    if (FriendlyName)
        Error = RegSetValueExW(Key, L"FriendlyName", 0, REG_SZ, (const BYTE *)FriendlyName, (lstrlenW(FriendlyName) + 1) * sizeof(WCHAR));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"DockingState", 0, REG_DWORD, (const BYTE *)&Docked, sizeof(Docked));
    ok(Error == ERROR_SUCCESS, "Describing profile %lu: %ld\n", Number, Error);
    RegCloseKey(Key);
    return TRUE;
}

static void
DeleteProfile(DWORD Number)
{
    WCHAR Path[128];
    LONG Error;

    wsprintfW(Path, PROFILES L"%04lu", Number);
    Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
    ok(Error == ERROR_SUCCESS, "Deleting profile %lu: %ld\n", Number, Error);
}

START_TEST(SetupDiGetHwProfileList)
{
    HWPROFILEINFO_W Info;
    CONFIGRET Result;
    ULONG Entry;
    DWORD Count;

    if (!IsUserAdmin())
    {
        skip("Adding a hardware profile needs administrator rights\n");
        return;
    }
    for (Entry = 0; Entry < _countof(Names); ++Entry)
    {
        Functions[Entry] = GetProcAddress(GetModuleHandleW(L"setupapi.dll"), Names[Entry]);
        ok(Functions[Entry] != NULL, "%s is not exported\n", Names[Entry]);
        if (!Functions[Entry])
            return;
    }
    ok(CM_Get_Hardware_Profile_InfoW(0, NULL, 0) == CR_INVALID_POINTER, "No buffer\n");
    ok(CM_Get_Hardware_Profile_InfoW(0, &Info, 1) == CR_INVALID_FLAG, "Unknown flag\n");
    if (!ReadProfiles())
    {
        ProfileCount = 1;
        ActiveIndex = 0;
        Profiles[0] = 1;
    }
    CheckLists();

    Count = ProfileCount;
    if (!AddProfile(NAMED, L"LiberNT test"))
        return;
    if (ReadProfiles())
    {
        ok(ProfileCount == Count + 1, "%lu profiles, expected %lu\n", ProfileCount, Count + 1);
        ok(Profiles[ProfileCount - 1] == NAMED, "The last profile is %lu\n", Profiles[ProfileCount - 1]);
        Result = GetInfo(ProfileCount - 1, &Info);
        ok(Result == CR_SUCCESS && !wcscmp(Info.HWPI_szFriendlyName, L"LiberNT test"), "Result %lu, name '%S'\n", Result, Info.HWPI_szFriendlyName);
        CheckLists();
    }
    if (AddProfile(NAMELESS, NULL))
    {
        Result = GetInfo(Count + 1, &Info);
        ok(Result == CR_REGISTRY_ERROR, "A profile without a name: %lu\n", Result);
        ok(Info.HWPI_ulHWProfile == NAMELESS, "A profile without a name has number %lu\n", Info.HWPI_ulHWProfile);
        for (Entry = 0; Entry < _countof(Names); ++Entry)
            CheckList(Entry, TRUE, _countof(Profiles), 3, NULL, ERROR_PNP_REGISTRY_ERROR);
        DeleteProfile(NAMELESS);
    }
    DeleteProfile(NAMED);
}
