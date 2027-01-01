/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installing a keyboard TIP after account creation preserves the selected sign-in keyboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/setup/libernt/applang.c"
#include "base/setup/libernt/oobe.c"
#include <hostwinreg.h>

#define TIP_CLSID L"{6B3A3F50-51D2-4C1E-9A37-1F528C0E4D71}"
#define TIP_PROFILE L"{6B3A3F51-51D2-4C1E-9A37-1F528C0E4D71}"
#define TIP_KEY L"SOFTWARE\\Microsoft\\CTF\\TIP\\" TIP_CLSID
#define USER_PROFILE L"Control Panel\\International\\User Profile"
#define PRELOAD L"Keyboard Layout\\Preload"

static SETUP_CHOICE Tip = { L"0411:" TIP_CLSID TIP_PROFILE };
static unsigned Writes[3], Refreshes;

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }

static BOOL WINAPI
Install(PCWSTR User, PCWSTR System, PCWSTR Software, PCWSTR Profile, DWORD Flags)
{
    unsigned Index = !User ? 0 : !wcscmp(User, L".DEFAULT") ? 1 : 2;

    HOST_CHECK(Index != 2 || !wcscmp(User, OOBE_DEFAULT_HIVE));
    HOST_CHECK(!wcscmp(Profile, Tip.Id));
    HOST_CHECK(Flags == ILOT_NOAPPLYTOCURRENTSESSION);
    Writes[Index]++;
    return TRUE;
}

HMODULE WINAPI
LoadLibraryW(LPCWSTR Name)
{
    HOST_CHECK(!wcscmp(Name, L"input.dll"));
    return (HMODULE)1;
}

FARPROC WINAPI
GetProcAddress(HMODULE Module, LPCSTR Name)
{
    HOST_CHECK(!strcmp(Name, "InstallLayoutOrTipUserReg"));
    return (FARPROC)Install;
}

int WINAPI
GetLocaleInfoW(LCID Locale, LCTYPE Type, LPWSTR Text, int Count)
{
    PCWSTR Name = Locale == 0x0411 ? L"ja-JP" : L"ko-KR";

    if (Type != LOCALE_SNAME)
        return 0;
    HOST_CHECK((SIZE_T)Count > wcslen(Name));
    wcscpy(Text, Name);
    return (int)wcslen(Name) + 1;
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Text, LPWSTR Result, DWORD Length) { lstrcpyW(Result, Text); return lstrlenW(Text) + 1; }
DWORD WINAPI GetFileAttributesW(LPCWSTR Path) { return wcscmp(Path, L"C:\\tip.dll") ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_NORMAL; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { *Token = (HANDLE)1; return TRUE; }
BOOL WINAPI LookupPrivilegeValueW(LPCWSTR System, LPCWSTR Name, PLUID Luid) { return TRUE; }
BOOL WINAPI
AdjustTokenPrivileges(HANDLE Token, BOOL Disable, PTOKEN_PRIVILEGES New, DWORD Size, PTOKEN_PRIVILEGES Previous, PDWORD Needed)
{
    return TRUE;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
BOOL WINAPI GetDefaultUserProfileDirectoryW(LPWSTR Path, LPDWORD Size) { wcscpy(Path, L"C:\\Default"); return TRUE; }

LONG WINAPI
RegLoadKeyW(HKEY Key, LPCWSTR Name, LPCWSTR File)
{
    HOST_CHECK(!wcscmp(File, L"C:\\Default\\NTUSER.DAT") && !HostRegKey(Key, Name));
    HostRegWalk(HostRegHandle(Key)->Key, Name, TRUE);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegUnLoadKeyW(HKEY Key, LPCWSTR Name)
{
    HOST_CHECK(HostRegKey(Key, Name) != NULL);
    HostRegRemove(HostRegKey(Key, Name), TRUE);
    return ERROR_SUCCESS;
}

LONG WINAPI
RegLoadMUIStringW(HKEY Key, LPCWSTR Name, LPWSTR Text, DWORD Size, LPDWORD Needed, DWORD Flags, LPCWSTR Directory)
{
    return ERROR_FILE_NOT_FOUND;
}

HKL WINAPI LoadKeyboardLayoutW(LPCWSTR Name, UINT Flags) { return (HKL)1; }
HKL WINAPI ActivateKeyboardLayout(HKL Layout, UINT Flags) { return Layout; }
BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Size, PVOID Data, UINT Flags) { return TRUE; }
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM Parameter, LPARAM Data) { return TRUE; }
UINT WINAPI GetKeyboardLayoutList(int Count, HKL *List) { List[0] = (HKL)1; return 1; }
BOOL WINAPI UnloadKeyboardLayout(HKL Layout) { HOST_CHECK(FALSE); return FALSE; }

LRESULT WINAPI
SendMessageTimeoutW(HWND Window, UINT Message, WPARAM Parameter, LPARAM Data, UINT Flags, UINT Timeout, PDWORD_PTR Result)
{
    HOST_CHECK(Message == WM_SETTINGCHANGE && !wcscmp((PCWSTR)Data, L"intl"));
    Refreshes++;
    return 1;
}

static void
CheckLanguages(PCWSTR Expected, DWORD Size)
{
    HOST_REG_VALUE *Value = HostRegGet(HKEY_CURRENT_USER, USER_PROFILE, L"Languages");

    HOST_CHECK(Value && Value->Type == REG_MULTI_SZ && Value->Size == Size && !memcmp(Value->Data, Expected, Size));
}

static void
CheckWrites(unsigned Expected)
{
    HOST_CHECK(Writes[0] == Expected && Writes[1] == Expected && Writes[2] == Expected);
    HOST_CHECK(!HostRegKey(HKEY_USERS, OOBE_DEFAULT_HIVE));
    HOST_CHECK(!HostRegHandles);
}

int main(void)
{
    static SETUPDATA Data;
    CHOICE_LIST Before = { 0 };
    static const WCHAR Initial[] = L"ja-JP\0en-US\0ja\0en-GB\0";
    static const WCHAR Expected[] = L"ja\0en-US\0en-GB\0";
    static const WCHAR Korean[] = L"ko\0ja\0en-US\0en-GB\0";

    HostRegSetString(HKEY_LOCAL_MACHINE, TIP_KEY L"\\Category\\Category\\" KEYBOARD_TIP_CATID L"\\" TIP_CLSID, NULL, L"");
    HostRegSetString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\" TIP_CLSID L"\\InprocServer32", NULL, L"C:\\tip.dll");
    HostRegSetString(HKEY_LOCAL_MACHINE, TIP_KEY L"\\LanguageProfile\\0x00000411\\" TIP_PROFILE, L"Description", L"Test");
    HostRegSetString(HKEY_CURRENT_USER, PRELOAD, L"1", L"00000411");
    HostRegWalk(HostRegHandle(HKEY_USERS)->Key, L".DEFAULT", TRUE);

    HostRegSet(HKEY_CURRENT_USER, USER_PROFILE, L"Languages", REG_MULTI_SZ, Initial, sizeof(Initial));
    EnsureDisplayLanguageInUserProfile(NULL, 0x0411);
    CheckLanguages(Expected, sizeof(Expected));
    EnsureDisplayLanguageInUserProfile(NULL, 0x0412);
    CheckLanguages(Korean, sizeof(Korean));

    wcscpy(Data.DefaultLanguage, L"00000411");
    wcscpy(Data.DefaultKBLayout, L"00000409");
    SyncNewlyInstalledTips(&Data, &Before);
    HOST_CHECK(!wcscmp(Data.DefaultKBLayout, L"00000409"));
    HOST_CHECK(!Data.SecondKBLayout[0]);
    HOST_CHECK(Refreshes == 1);
    CheckWrites(1);

    Before.Items = &Tip;
    Before.Count = 1;
    SyncNewlyInstalledTips(&Data, &Before);
    HOST_CHECK(Refreshes == 1);
    CheckWrites(1);

    Before.Count = 0;
    wcscpy(Data.DefaultKBLayout, L"00000409");
    wcscpy(Data.SecondKBLayout, L"00000407");
    SyncNewlyInstalledTips(&Data, &Before);
    HOST_CHECK(!wcscmp(Data.DefaultKBLayout, L"00000409"));
    HOST_CHECK(!wcscmp(Data.SecondKBLayout, L"00000407"));
    HOST_CHECK(Refreshes == 2);
    CheckWrites(2);
    return HOST_CHECK_DONE();
}
