/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Regional format selection, cancellation and retry in Settings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <stdlib.h>

#define INTL_KEY L"Control Panel\\International"
#define LIMIT 30000

static DWORD WriteIndex, FailAt;
static BOOL AfterWrite, Injected, DenyRestore, RestoreDenied;

static BOOL WINAPI TestSetLocaleInfo(LCID Id, LCTYPE Type, PCWSTR Value)
{
    if (Injected || ++WriteIndex != FailAt)
        return SetLocaleInfoW(Id, Type, Value);
    if (AfterWrite && !SetLocaleInfoW(Id, Type, Value))
        return FALSE;
    Injected = TRUE;
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static LONG WINAPI TestSetValue(HKEY Key, PCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    LONG Error;

    if (Injected && DenyRestore && !lstrcmpW(Name, L"Locale"))
    {
        RestoreDenied = TRUE;
        return ERROR_WRITE_FAULT;
    }
    if (Injected || ++WriteIndex != FailAt)
        return RegSetValueExW(Key, Name, Reserved, Type, Data, Size);
    if (AfterWrite)
    {
        Error = RegSetValueExW(Key, Name, Reserved, Type, Data, Size);
        if (Error)
            return Error;
    }
    Injected = TRUE;
    return ERROR_ACCESS_DENIED;
}

static LONG WINAPI TestDeleteValue(HKEY Key, PCWSTR Name)
{
    if (Injected && DenyRestore && !lstrcmpW(Name, L"Locale"))
    {
        RestoreDenied = TRUE;
        return ERROR_WRITE_FAULT;
    }
    return RegDeleteValueW(Key, Name);
}

#define RegDeleteValueW TestDeleteValue
#define SetLocaleInfoW TestSetLocaleInfo
#define RegSetValueExW TestSetValue
#include "regionalformat.h"
#undef RegSetValueExW
#undef RegDeleteValueW
#undef SetLocaleInfoW

static BOOL CheckProfile(HKEY Key, REGIONAL_VALUE *Saved, BOOL Capture)
{
    DWORD Index;
    BOOL Matches = TRUE;

    for (Index = 0; Index < _countof(RegionalFields); ++Index)
    {
        REGIONAL_VALUE *Value = &Saved[Index];
        PCWSTR Name = RegionalFields[Index].Name;
        LCTYPE Type = RegionalFields[Index].Type;
        WCHAR Format[80];
        BYTE Data[sizeof(Value->Data)];
        DWORD Kind, Size = sizeof(Data);
        LONG Error = RegQueryValueExW(Key, Name, NULL, &Kind, Data, &Size);

        if ((Error && Error != ERROR_FILE_NOT_FOUND) ||
            (Type && !GetLocaleInfoEx(NULL, Type, Format, _countof(Format))))
        {
            ok(FALSE, "Cannot read %ls, registry status %ld\n", Name, Error);
            return FALSE;
        }
        if (Capture)
        {
            Value->Present = !Error;
            if (!Error)
            {
                Value->Size = Size;
                Value->Kind = Kind;
                memcpy(Value->Data, Data, Size);
            }
            if (Type)
                lstrcpyW(Value->Previous, Format);
        }
        else if (Value->Present != !Error ||
                 (!Error && (Kind != Value->Kind || Size != Value->Size || memcmp(Value->Data, Data, Size))) ||
                 (Type && lstrcmpW(Value->Previous, Format)))
        {
            trace("Changed %ls at write %lu, after %d\n", Name, FailAt, AfterWrite);
            Matches = FALSE;
        }
    }
    return Matches;
}

static void ExerciseRollback(void)
{
    REGIONAL_VALUE Saved[_countof(RegionalFields)];
    HKEY Key;
    DWORD Error, Step;
    BOOL Restored;
    PCWSTR Target = GetUserDefaultLCID() == 0x407 ? L"en-US" : L"de-DE";

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, INTL_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(!Error, "Cannot open disposable profile, error %lu\n", Error);
    if (Error)
        return;
    if (!CheckProfile(Key, Saved, TRUE))
        goto done;

    AfterWrite = FALSE;
    FailAt = 32;
    WriteIndex = 0;
    Injected = FALSE;
    DenyRestore = TRUE;
    Error = SetRegionalFormat(Target);
    ok(Injected && RestoreDenied && Error == ERROR_CAN_NOT_COMPLETE,
       "Expected incomplete recovery, injected %d, denied %d, error %lu\n", Injected, RestoreDenied, Error);
    DenyRestore = FALSE;
    if (RestoreDenied)
    {
        REGIONAL_VALUE *Locale = &Saved[_countof(Saved) - 2];

        if (Locale->Present)
            Error = RegSetValueExW(Key, L"Locale", 0, Locale->Kind, Locale->Data, Locale->Size);
        else
            Error = RegDeleteValueW(Key, L"Locale");
        Restored = !Error && CheckProfile(Key, Saved, FALSE);
        ok(Restored, "Profile cleanup failed, error %lu\n", Error);
        if (!Restored)
            goto done;
    }

    /* Exercise the time format first after a write so a broken rollback exposes its derived values. */
    for (Step = 0; Step < 64; ++Step)
    {
        AfterWrite = Step >= 32;
        FailAt = AfterWrite ? (Step + 22) % 32 + 1 : Step + 1;
        WriteIndex = 0;
        Injected = FALSE;
        Error = SetRegionalFormat(Target);
        Restored = CheckProfile(Key, Saved, FALSE);
        ok(Injected && Error == ERROR_ACCESS_DENIED && Restored,
           "Write %lu, after %d, injected %d, error %lu, restored %d\n",
           FailAt, AfterWrite, Injected, Error, Restored);
        if (!Restored || !Injected)
            goto done;
    }

done:
    RegCloseKey(Key);
}


static void CheckFormats(PCWSTR Name, GEOID Country, LANGID Language, BOOL Initial)
{
    WCHAR Current[LOCALE_NAME_MAX_LENGTH], Expected[128], Actual[128];
    SYSTEMTIME Date = { 2026, 12, 0, 19 };
    DWORD Size = sizeof(Current);
    LONG Status = RegGetValueW(HKEY_CURRENT_USER, INTL_KEY, L"LocaleName", RRF_RT_REG_SZ, NULL, Current, &Size);

    /* A new profile can have only the hexadecimal Locale. After a change require LocaleName. */
    if (Initial && Status == ERROR_FILE_NOT_FOUND)
    {
        WCHAR Id[9], ExpectedId[9];
        LCID Locale = LocaleNameToLCID(Name, 0);

        wsprintfW(ExpectedId, L"%08lx", Locale);
        Size = sizeof(Id);
        Status = RegGetValueW(HKEY_CURRENT_USER, INTL_KEY, L"Locale", RRF_RT_REG_SZ, NULL, Id, &Size);
        trace("Initial LocaleName absent, Locale %ls\n", Status ? L"(unavailable)" : Id);
        ok(!Status && Locale && !lstrcmpiW(Id, ExpectedId),
           "Initial Locale does not match %ls (status %ld)\n", Name, Status);
    }
    else
    {
        ok(!Status && !lstrcmpiW(Current, Name), "Saved LocaleName does not match %ls (status %ld)\n",
           Name, Status);
    }
    ok(GetUserGeoID(GEOCLASS_NATION) == Country, "Country changed\n");
    ok(GetUserDefaultUILanguage() == Language, "Display language changed\n");
    ok(GetDateFormatEx(Name, DATE_SHORTDATE, &Date, NULL, Expected, _countof(Expected), NULL) &&
       GetDateFormatEx(NULL, DATE_SHORTDATE, &Date, NULL, Actual, _countof(Actual), NULL) &&
       !lstrcmpW(Expected, Actual), "Short date differs for %ls\n", Name);
    ok(GetNumberFormatEx(Name, 0, L"1234.56", NULL, Expected, _countof(Expected)) &&
       GetNumberFormatEx(NULL, 0, L"1234.56", NULL, Actual, _countof(Actual)) &&
       !lstrcmpW(Expected, Actual), "Number differs for %ls\n", Name);
    ok(GetCurrencyFormatEx(Name, 0, L"1234.56", NULL, Expected, _countof(Expected)) &&
       GetCurrencyFormatEx(NULL, 0, L"1234.56", NULL, Actual, _countof(Actual)) &&
       !lstrcmpW(Expected, Actual), "Currency differs for %ls\n", Name);
    trace("Profile %ls, current API LCID %lx\n", Name, GetUserDefaultLCID());
}

static void FreshProcess(PCWSTR Name, GEOID Country, LANGID Language, BOOL Initial)
{
    WCHAR Path[MAX_PATH], Command[2 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Exit = 1;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" RegionalFormat %s %s %ld %u", Path,
              Initial ? L"initial" : L"read", Name, Country, Language);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "Could not launch probe: %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Info.hProcess, LIMIT);
    GetExitCodeProcess(Info.hProcess, &Exit);
    ok(Exit == 0, "Fresh process returned %lu\n", Exit);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static HWND Dialog;
static HWND Watched;
static BOOL Destroyed;
static HANDLE SettingsProcess;

static BOOL ReadCombo(HWND Combo, UINT Message, LPARAM Param, ULONGLONG End, int *Value)
{
    DWORD_PTR Result;
    ULONGLONG Now = GetTickCount64();

    if (Now >= End || !SendMessageTimeoutW(Combo, Message, Message == CB_FINDSTRINGEXACT ? -1 : 0, Param,
                                          SMTO_ABORTIFHUNG, (DWORD)(End - Now), &Result))
        return FALSE;
    *Value = (int)Result;
    return *Value >= 0;
}

static HWND FindFormat(HWND Window, PCWSTR Label, int *Count, int *Target, int *Selection)
{
    ULONGLONG End = GetTickCount64() + LIMIT;
    HWND Combo;
    int Items, Index;

    /* Rebuild destroys the old controls before filling the replacement list.
     * A failed send to a disappearing control can look like item zero. */
    do
    {
        Combo = NULL;
        while ((Combo = FindWindowExW(Window, Combo, L"ComboBox", NULL)))
        {
            if (ReadCombo(Combo, CB_GETCOUNT, 0, End, &Items) && (!*Count || Items == *Count) &&
                ReadCombo(Combo, CB_FINDSTRINGEXACT, (LPARAM)Label, End, &Index) &&
                Index < Items && (!*Count || Index == *Target) &&
                ReadCombo(Combo, CB_GETCURSEL, 0, End, Selection) && *Selection < Items)
            {
                *Count = Items;
                *Target = Index;
                return Combo;
            }
        }
    } while (GetTickCount64() < End && WaitForSingleObject(SettingsProcess, 10) == WAIT_TIMEOUT);
    return NULL;
}

static void CALLBACK OnEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child,
                             DWORD Thread, DWORD Time)
{
    WCHAR Class[32];

    if (Object != OBJID_WINDOW)
        return;
    if (Event == EVENT_OBJECT_DESTROY && Window == Watched)
        Destroyed = TRUE;
    if (Event == EVENT_OBJECT_SHOW && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"#32770"))
        Dialog = Window;
}

static BOOL WaitForEvent(BOOL Error)
{
    MSG Msg;
    ULONGLONG End = GetTickCount64() + LIMIT;
    ULONGLONG Now;

    for (;;)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        if (Error ? Dialog != NULL : Destroyed)
            return TRUE;
        Now = GetTickCount64();
        if (Now >= End || MsgWaitForMultipleObjects(1, &SettingsProcess, FALSE, (DWORD)(End - Now),
                                                     QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
    }
}

static void Pick(HWND Combo, int Target)
{
    Watched = Combo;
    Destroyed = FALSE;
    SendMessageW(Combo, CB_SETCURSEL, Target, 0);
    SendMessageW(GetParent(Combo), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(Combo), CBN_SELENDOK), (LPARAM)Combo);
}

static BOOL FailPick(HWND Combo, int Target)
{
    SECURITY_DESCRIPTOR Descriptor;
    PACL Original, Temporary = NULL;
    BOOL Present, Defaulted;
    BYTE World[SECURITY_MAX_SID_SIZE];
    DWORD WorldSize = sizeof(World);
    HKEY Key;
    DWORD Size = 0;
    PSECURITY_DESCRIPTOR Saved = NULL;
    BOOL Result = FALSE;
    LONG Status;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, INTL_KEY, 0, READ_CONTROL | WRITE_DAC, &Key))
        return FALSE;
    RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, NULL, &Size);
    Saved = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Size || !Saved || RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved, &Size) ||
        !InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !GetSecurityDescriptorDacl(Saved, &Present, &Original, &Defaulted) || !Present || !Original ||
        !CreateWellKnownSid(WinWorldSid, NULL, World, &WorldSize))
        goto done;
    Size = Original->AclSize + sizeof(ACCESS_DENIED_ACE) + WorldSize;
    Temporary = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Temporary || !InitializeAcl(Temporary, Size, Original->AclRevision) ||
        !AddAccessDeniedAce(Temporary, Original->AclRevision, KEY_SET_VALUE, World))
        goto done;
    for (DWORD i = 0; i < Original->AceCount; ++i)
    {
        ACE_HEADER *Ace;
        if (!GetAce(Original, i, (void **)&Ace) ||
            !AddAce(Temporary, Original->AclRevision, MAXDWORD, Ace, Ace->AceSize))
            goto done;
    }
    if (!SetSecurityDescriptorDacl(&Descriptor, TRUE, Temporary, FALSE) ||
        RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, &Descriptor))
        goto done;
    Pick(Combo, Target);
    Result = WaitForEvent(TRUE);
    Status = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved);
    ok(!Status, "Restoring registry permissions failed: %ld\n", Status);
    Result = Result && !Status;
done:
    if (Temporary)
        HeapFree(GetProcessHeap(), 0, Temporary);
    if (Saved)
        HeapFree(GetProcessHeap(), 0, Saved);
    RegCloseKey(Key);
    return Result;
}

static void ExercisePicker(void)
{
    WCHAR Path[MAX_PATH], Command[2 * MAX_PATH], Label[128];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window = NULL, Combo, Menu;
    HWINEVENTHOOK Hook = NULL;
    int Initial, Target = 0, Count = 0, Paged, Restored;
    RECT Bounds;
    MONITORINFO Monitor = { sizeof(Monitor) };
    GEOID Country = GetUserGeoID(GEOCLASS_NATION);
    LANGID Language = GetUserDefaultUILanguage();
    DWORD Pid;

    if (FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        skip("Close Settings before running the disposable profile test\n");
        return;
    }
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    wsprintfW(Command, L"\"%s\" ms-settings:regionlanguage", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "Settings launch failed: %lu\n", GetLastError());
        return;
    }
    SettingsProcess = Info.hProcess;
    WaitForInputIdle(Info.hProcess, LIMIT);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    if (!Window || !GetWindowThreadProcessId(Window, &Pid) || Pid != Info.dwProcessId)
    {
        ok(FALSE, "Missing Settings window\n");
        Window = NULL;
        goto done;
    }
    GetLocaleInfoEx(L"en-MY", LOCALE_SLOCALIZEDDISPLAYNAME, Label, _countof(Label));
    Combo = FindFormat(Window, Label, &Count, &Target, &Initial);
    ok(Combo != NULL, "No regional format picker for en-MY\n");
    if (!Combo)
        goto done;
    if (Target == Initial)
    {
        skip("Use a disposable profile with a different starting format\n");
        goto done;
    }
    SendMessageW(Combo, CB_SHOWDROPDOWN, TRUE, 0);
    Menu = FindWindowW(L"LiberNTSettingsMenu", NULL);
    if (!Menu || !GetWindowRect(Menu, &Bounds) ||
        !GetMonitorInfoW(MonitorFromWindow(Menu, MONITOR_DEFAULTTONEAREST), &Monitor))
    {
        ok(FALSE, "Dropdown did not open\n");
        goto done;
    }
    ok(Count * 32 > Monitor.rcWork.bottom - Monitor.rcWork.top &&
       Bounds.bottom - Bounds.top <= Monitor.rcWork.bottom - Monitor.rcWork.top,
       "List of %d items does not fit the work area\n", Count);
    SendMessageW(Combo, WM_KEYDOWN, VK_HOME, 0);
    SendMessageW(Combo, WM_KEYDOWN, VK_NEXT, 0);
    Paged = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
    ok(Paged > 1 && Paged < Count - 1, "Page Down selected %d of %d\n", Paged, Count);
    SendMessageW(Combo, WM_KEYDOWN, VK_PRIOR, 0);
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == 0, "Page Up did not return to first entry\n");
    SendMessageW(Combo, WM_KEYDOWN, VK_ESCAPE, 0);
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == Initial, "Escape changed the committed format\n");
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, NULL, OnEvent,
                           Info.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
    if (!Hook || !FailPick(Combo, Target))
    {
        ok(FALSE, "Could not exercise failed write\n");
        goto done;
    }
    Combo = FindFormat(Window, Label, &Count, &Target, &Restored);
    ok(Combo && Restored == Initial, "Failed choice still displayed\n");
    Watched = Combo;
    Destroyed = FALSE;
    PostMessageW(Dialog, WM_COMMAND, IDOK, 0);
    if (!Combo)
        goto done;
    ok(WaitForEvent(FALSE), "Selector did not reload after the error dialog\n");
    Combo = FindFormat(Window, Label, &Count, &Target, &Restored);
    if (!Combo)
    {
        ok(FALSE, "Missing selector after failed write\n");
        goto done;
    }
    ok(Restored == Initial, "Saved choice was not restored: initial %d, restored %d, target %d\n",
       Initial, Restored, Target);
    Pick(Combo, Target);
    ok(WaitForEvent(FALSE), "Retry did not rebuild Settings\n");
    Combo = FindFormat(Window, Label, &Count, &Target, &Restored);
    ok(Combo && Restored == Target, "Retry did not select en-MY\n");
    FreshProcess(L"en-MY", Country, Language, FALSE);
done:
    if (Hook)
        UnhookWinEvent(Hook);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, LIMIT);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(RegionalFormat)
{
    char **Args;
    int Count = winetest_get_mainargs(&Args);
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];

    if (Count == 6 && (!strcmp(Args[2], "read") || !strcmp(Args[2], "initial")))
    {
        if (MultiByteToWideChar(CP_ACP, 0, Args[3], -1, Name, _countof(Name)))
            CheckFormats(Name, atol(Args[4]), (LANGID)atoi(Args[5]), !strcmp(Args[2], "initial"));
        else
            ok(FALSE, "Invalid locale argument\n");
        return;
    }
    if (Count == 3 && !strcmp(Args[2], "rollback-disposable"))
    {
        ExerciseRollback();
        return;
    }
    if (Count == 3 && !strcmp(Args[2], "disposable"))
    {
        ExercisePicker();
        return;
    }
    if (GetUserDefaultLocaleName(Name, _countof(Name)))
        FreshProcess(Name, GetUserGeoID(GEOCLASS_NATION), GetUserDefaultUILanguage(), TRUE);
    else
        ok(FALSE, "Cannot read the current locale\n");
}
