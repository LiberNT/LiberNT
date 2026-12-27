/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installing a keyboard TIP after account creation preserves the selected sign-in keyboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/applang.c"
#include <userenv.h>
#include <libernt/inputlanguage.h>
#include "tip_sync_types.h"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)

static SETUP_CHOICE Tip = { L"0411:{6B3A3F50-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F51-51D2-4C1E-9A37-1F528C0E4D71}" };
static unsigned Checks, Failures, Writes[3], Refreshes;
static BOOL ComponentsOnly;
HANDLE ProcessHeap;

static BOOL WINAPI Install(PCWSTR User, PCWSTR System, PCWSTR Software, PCWSTR Profile, DWORD Flags)
{
    unsigned Index = !User ? 0 : !wcscmp(User, L".DEFAULT") ? 1 : 2;

    CHECK(Index != 2 || !wcscmp(User, OOBE_DEFAULT_HIVE));
    CHECK(!wcscmp(Profile, Tip.Id));
    CHECK(Flags == ILOT_NOAPPLYTOCURRENTSESSION);
    Writes[Index]++;
    return TRUE;
}

static PFN_INSTALLLAYOUTORTIPUSERREG GetInstallLayoutOrTipUserReg(VOID) { return Install; }
static WCHAR Languages[128];
static DWORD Bytes;

int WINAPI GetLocaleInfoW(LCID Locale, LCTYPE Type, LPWSTR Text, int Count)
{
    PCWSTR Name = Locale == 0x0411 ? L"ja-JP" : L"ko-KR";
    CHECK(Type == LOCALE_SNAME && (SIZE_T)Count > wcslen(Name));
    wcscpy(Text, Name);
    return (int)wcslen(Name) + 1;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options,
                            REGSAM Access, LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    *Result = Key;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (*Size < Bytes)
        return ERROR_MORE_DATA;
    *Type = REG_MULTI_SZ;
    *Size = Bytes;
    memcpy(Data, Languages, Bytes);
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    CHECK(!wcscmp(Name, L"Languages") && Type == REG_MULTI_SZ && Size <= sizeof(Languages));
    if (Size > sizeof(Languages))
        return ERROR_MORE_DATA;
    memcpy(Languages, Data, Size);
    Bytes = Size;
    return ERROR_SUCCESS;
}

static VOID ApplyCurrentSessionInput(VOID) { Refreshes++; }
static BOOL EnableTokenPrivilege(PCWSTR Privilege) { return TRUE; }
static VOID EnumerateRegisteredKeyboardTips(PCHOICE_LIST List) { List->Items = &Tip; List->Count = 1; }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { CHECK(Block == &Tip); return TRUE; }
BOOL WINAPI GetDefaultUserProfileDirectoryW(LPWSTR Path, LPDWORD Size) { wcscpy(Path, L"C:\\Default"); return TRUE; }
LONG WINAPI RegLoadKeyW(HKEY Key, LPCWSTR Name, LPCWSTR File) { return ERROR_SUCCESS; }
LONG WINAPI RegUnLoadKeyW(HKEY Key, LPCWSTR Name) { return ERROR_SUCCESS; }
LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    *Result = Key;
    return ERROR_SUCCESS;
}

#define wcstoul(Text, End, Base) ParseHexKlid(Text)
#include "tip_sync.h"

int main(void)
{
    static SETUPDATA Data;
    CHOICE_LIST Before = { 0 };

    static const WCHAR Initial[] = L"ja-JP\0en-US\0ja\0en-GB\0";
    static const WCHAR Expected[] = L"ja\0en-US\0en-GB\0";
    static const WCHAR Korean[] = L"ko\0ja\0en-US\0en-GB\0";

    memcpy(Languages, Initial, sizeof(Initial));
    Bytes = sizeof(Initial);
    EnsureDisplayLanguageInUserProfile(NULL, 0x0411);
    CHECK(Bytes == sizeof(Expected) && !memcmp(Languages, Expected, Bytes));
    EnsureDisplayLanguageInUserProfile(NULL, 0x0412);
    CHECK(Bytes == sizeof(Korean) && !memcmp(Languages, Korean, Bytes));

    wcscpy(Data.DefaultLanguage, L"00000411");
    wcscpy(Data.DefaultKBLayout, L"00000409");
    SyncNewlyInstalledTips(&Data, &Before);
    CHECK(!wcscmp(Data.DefaultKBLayout, L"00000409"));
    CHECK(!Data.SecondKBLayout[0]);
    CHECK(Writes[0] == 1 && Writes[1] == 1 && Writes[2] == 1);

    Before.Items = &Tip;
    Before.Count = 1;
    SyncNewlyInstalledTips(&Data, &Before);
    CHECK(Writes[0] == 1 && Writes[1] == 1 && Writes[2] == 1);
    CHECK(Refreshes == 1);

    Before.Count = 0;
    wcscpy(Data.DefaultKBLayout, L"00000409");
    wcscpy(Data.SecondKBLayout, L"00000407");
    SyncNewlyInstalledTips(&Data, &Before);
    CHECK(!wcscmp(Data.DefaultKBLayout, L"00000409"));
    CHECK(!wcscmp(Data.SecondKBLayout, L"00000407"));
    CHECK(Writes[0] == 2 && Writes[1] == 2 && Writes[2] == 2);
    CHECK(Refreshes == 2);
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
