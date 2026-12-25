/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Language & region and Language options enumerate input languages, substituted keyboards and TSF TIPs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <initguid.h>
#include <msctf.h>
#include <strsafe.h>

#define MAX_ROWS               64
#define ILOT_UNINSTALL         0x00000001
#define ILOT_DEFPROFILE        0x00000002
#define ILOT_CLEANINSTALL      0x00000040
#define ILOT_NOAPPLYTOCURRENTSESSION 0x00000020

#define TEST_TIP_CLSID      L"{6B3A3F80-51D2-4C1E-9A37-1F528C0E4D71}"
#define TEST_TIP_PROFILE    L"{6B3A3F81-51D2-4C1E-9A37-1F528C0E4D71}"
#define TEST_TIP_NAME       L"LiberNT Settings Test IME"
#define TEST_TIP_ENTRY      L"0411:" TEST_TIP_CLSID TEST_TIP_PROFILE
#define TEST_ZH_PROFILE1    L"{6B3A3F82-51D2-4C1E-9A37-1F528C0E4D71}"
#define TEST_ZH_NAME1       L"LiberNT Settings Test Pinyin"
#define TEST_ZH_ENTRY1      L"0804:" TEST_TIP_CLSID TEST_ZH_PROFILE1
#define TEST_ZH_PROFILE2    L"{6B3A3F83-51D2-4C1E-9A37-1F528C0E4D71}"
#define TEST_ZH_NAME2       L"LiberNT Settings Test Wubi"
#define TEST_ZH_ENTRY2      L"0804:" TEST_TIP_CLSID TEST_ZH_PROFILE2

static const CLSID CLSID_SettingsTestTip =
    {0x6b3a3f80, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};
static const GUID GUID_SettingsTestProfile =
    {0x6b3a3f81, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};
static const GUID GUID_SettingsTestZhProfile1 =
    {0x6b3a3f82, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};
static const GUID GUID_SettingsTestZhProfile2 =
    {0x6b3a3f83, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};

typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIP)(LPCWSTR, DWORD);

typedef struct _PAGE_ROWS
{
    UINT Count;
    BOOL Done;
    WCHAR Group[MAX_ROWS][64];
    WCHAR Kind[MAX_ROWS][16];
    WCHAR Title[MAX_ROWS][128];
    WCHAR Value[MAX_ROWS][128];
} PAGE_ROWS;

static const WCHAR s_szBackup[] = L"Software\\LiberNTSettingsLangBackup";
static const WCHAR s_szUserProfile[] = L"Control Panel\\International\\User Profile";
static const WCHAR s_szPreload[] = L"Keyboard Layout\\Preload";
static const WCHAR s_szSubstitutes[] = L"Keyboard Layout\\Substitutes";
static const WCHAR s_szAssemblies[] = L"Software\\Microsoft\\CTF\\Assemblies";
static const WCHAR s_szSortOrder[] = L"Software\\Microsoft\\CTF\\SortOrder";
static const WCHAR s_szUserTip[] = L"Software\\Microsoft\\CTF\\TIP";

static void
BackupKey(LPCWSTR pszKey, LPCWSTR pszSlot, BOOL bRestore)
{
    WCHAR szSaved[128];
    LPCWSTR pszSrc = bRestore ? szSaved : pszKey;
    LPCWSTR pszDst = bRestore ? pszKey : szSaved;
    HKEY hSrc, hDst;

    StringCchPrintfW(szSaved, _countof(szSaved), L"%s\\%s", s_szBackup, pszSlot);
    RegDeleteTreeW(HKEY_CURRENT_USER, pszDst);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, pszSrc, 0, KEY_READ, &hSrc) != ERROR_SUCCESS)
        return;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, pszDst, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hDst, NULL) == ERROR_SUCCESS)
    {
        RegCopyTreeW(hSrc, NULL, hDst);
        RegCloseKey(hDst);
    }
    RegCloseKey(hSrc);
}

static BOOL
ReadDebugText(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PWSTR Text, DWORD Count)
{
    SIZE_T Read = 0;
    DWORD Length = min(Info->nDebugStringLength, Count - 1);

    Text[0] = 0;
    if (!Info->fUnicode)
    {
        CHAR Ansi[512];

        Length = min(Length, (DWORD)sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = 0;
        return MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, Count) > 0;
    }
    if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
        return FALSE;
    Text[Read / sizeof(WCHAR)] = 0;
    return TRUE;
}

static VOID
Field(PWSTR *Cursor, PWSTR Out, UINT Count)
{
    PWSTR End = wcsstr(*Cursor, L" | ");
    UINT Length = End ? (UINT)(End - *Cursor) : lstrlenW(*Cursor);

    while (Length && ((*Cursor)[Length - 1] == L'\r' || (*Cursor)[Length - 1] == L'\n'))
        Length--;
    lstrcpynW(Out, *Cursor, min(Length + 1, Count));
    *Cursor = End ? End + 3 : *Cursor + lstrlenW(*Cursor);
}

static DWORD
RunRows(PCWSTR Uri, PAGE_ROWS *Rows)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[512];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    DWORD Code = MAXDWORD;
    BOOL Exited = FALSE;

    ZeroMemory(Rows, sizeof(*Rows));
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" /selftest settings-rows %s", Path, Uri);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return GetLastError();

    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        DWORD Status = DBG_CONTINUE;

        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT &&
            ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
            !wcsncmp(Text, L"SETROWS: ", 9))
        {
            if (!wcsncmp(Text, L"SETROWS: DONE", 13))
            {
                Rows->Done = TRUE;
            }
            else if (Rows->Count < MAX_ROWS)
            {
                PWSTR Cursor = Text + 9;

                Field(&Cursor, Rows->Group[Rows->Count], _countof(Rows->Group[0]));
                Field(&Cursor, Rows->Kind[Rows->Count], _countof(Rows->Kind[0]));
                Field(&Cursor, Rows->Title[Rows->Count], _countof(Rows->Title[0]));
                Field(&Cursor, Rows->Value[Rows->Count], _countof(Rows->Value[0]));
                Rows->Count++;
            }
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
            Status = DBG_EXCEPTION_NOT_HANDLED;
        else if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        else if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
            CloseHandle(Event.u.LoadDll.hFile);
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
        {
            Exited = TRUE;
            Code = Event.u.ExitProcess.dwExitCode;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
RegisterTestTip(BOOL bRegister)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    ITfCategoryMgr *pCat = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                          &IID_ITfInputProcessorProfiles, (void **)&pProfiles);
    if (FAILED(hr) || !pProfiles)
        return FALSE;

    if (!bRegister)
    {
        pProfiles->lpVtbl->Unregister(pProfiles, &CLSID_SettingsTestTip);
        pProfiles->lpVtbl->Release(pProfiles);
        return TRUE;
    }

    hr = pProfiles->lpVtbl->Register(pProfiles, &CLSID_SettingsTestTip);
    if (SUCCEEDED(hr))
    {
        hr = pProfiles->lpVtbl->AddLanguageProfile(pProfiles, &CLSID_SettingsTestTip, 0x0411,
                                                   &GUID_SettingsTestProfile, TEST_TIP_NAME,
                                                   (ULONG)wcslen(TEST_TIP_NAME), L"msctf.dll", 9, 0);
    }
    if (SUCCEEDED(hr))
    {
        hr = pProfiles->lpVtbl->AddLanguageProfile(pProfiles, &CLSID_SettingsTestTip, 0x0804,
                                                   &GUID_SettingsTestZhProfile1, TEST_ZH_NAME1,
                                                   (ULONG)wcslen(TEST_ZH_NAME1), L"msctf.dll", 9, 0);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(CoCreateInstance(&CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                                                    &IID_ITfCategoryMgr, (void **)&pCat)))
    {
        pCat->lpVtbl->RegisterCategory(pCat, &CLSID_SettingsTestTip, &GUID_TFCAT_TIP_KEYBOARD,
                                       &CLSID_SettingsTestTip);
        pCat->lpVtbl->Release(pCat);
    }
    pProfiles->lpVtbl->Release(pProfiles);
    return SUCCEEDED(hr);
}

static BOOL
RegisterSecondZhProfile(VOID)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                          &IID_ITfInputProcessorProfiles, (void **)&pProfiles);
    if (FAILED(hr) || !pProfiles)
        return FALSE;
    hr = pProfiles->lpVtbl->AddLanguageProfile(pProfiles, &CLSID_SettingsTestTip, 0x0804,
                                               &GUID_SettingsTestZhProfile2, TEST_ZH_NAME2,
                                               (ULONG)wcslen(TEST_ZH_NAME2), L"msctf.dll", 9, 0);
    pProfiles->lpVtbl->Release(pProfiles);
    return SUCCEEDED(hr);
}

static void
BuildAllZhKeyboardTipSpec(PWSTR Spec, SIZE_T cchSpec)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    IEnumTfLanguageProfiles *pEnum = NULL;
    TF_LANGUAGEPROFILE tip;
    ULONG fetched;

    StringCchCopyW(Spec, cchSpec, L"0409:00000409;" TEST_ZH_ENTRY1);
    if (FAILED(CoCreateInstance(&CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                                &IID_ITfInputProcessorProfiles, (void **)&pProfiles)) || !pProfiles)
    {
        return;
    }
    if (SUCCEEDED(pProfiles->lpVtbl->EnumLanguageProfiles(pProfiles, 0x0804, &pEnum)) && pEnum)
    {
        while (pEnum->lpVtbl->Next(pEnum, 1, &tip, &fetched) == S_OK && fetched == 1)
        {
            WCHAR clsid[64], guid[64], entry[128];

            if (!IsEqualGUID(&tip.catid, &GUID_TFCAT_TIP_KEYBOARD))
                continue;
            if (IsEqualCLSID(&tip.clsid, &CLSID_SettingsTestTip) &&
                IsEqualGUID(&tip.guidProfile, &GUID_SettingsTestZhProfile1))
            {
                continue;
            }
            StringFromGUID2(&tip.clsid, clsid, _countof(clsid));
            StringFromGUID2(&tip.guidProfile, guid, _countof(guid));
            if (SUCCEEDED(StringCchPrintfW(entry, _countof(entry), L";0804:%s%s", clsid, guid)))
                StringCchCatW(Spec, cchSpec, entry);
        }
        pEnum->lpVtbl->Release(pEnum);
    }
    pProfiles->lpVtbl->Release(pProfiles);
}

START_TEST(LanguagePage)
{
    HMODULE hInput = LoadLibraryW(L"input.dll");
    PFN_INSTALLLAYOUTORTIP pInstall = hInput ? (PFN_INSTALLLAYOUTORTIP)GetProcAddress(hInput, "InstallLayoutOrTip")
                                             : NULL;
    PAGE_ROWS Rows;
    WCHAR szUsLayout[256] = L"";
    HKEY hLayout;
    DWORD cbSize;
    UINT i, cNav = 0;
    BOOL bFoundTip = FALSE, bFoundUs = FALSE;

    if (!pInstall)
    {
        skip("InstallLayoutOrTip is not available\n");
        return;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (!RegisterTestTip(TRUE))
    {
        skip("Registering test TIP requires administrator privileges\n");
        CoUninitialize();
        return;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\00000409",
                      0, KEY_QUERY_VALUE, &hLayout) == ERROR_SUCCESS)
    {
        if (RegLoadMUIStringW(hLayout, L"Layout Display Name", szUsLayout, sizeof(szUsLayout), &cbSize, 0, NULL) !=
            ERROR_SUCCESS)
        {
            cbSize = sizeof(szUsLayout);
            RegGetValueW(hLayout, NULL, L"Layout Text", RRF_RT_REG_SZ, NULL, szUsLayout, &cbSize);
        }
        RegCloseKey(hLayout);
    }

    BackupKey(s_szUserProfile, L"UserProfile", FALSE);
    BackupKey(s_szPreload, L"Preload", FALSE);
    BackupKey(s_szSubstitutes, L"Substitutes", FALSE);
    BackupKey(s_szAssemblies, L"Assemblies", FALSE);
    BackupKey(s_szSortOrder, L"SortOrder", FALSE);
    BackupKey(s_szUserTip, L"UserTip", FALSE);

    ok_int(pInstall(L"0409:00000409;0411:00000409;" TEST_TIP_ENTRY,
                    ILOT_CLEANINSTALL | ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);

    ok_long(RunRows(L"regionlanguage", &Rows), 0);
    ok_int(Rows.Done, TRUE);
    for (i = 0; i < Rows.Count; i++)
    {
        if (!wcscmp(Rows.Kind[i], L"Navigate"))
            cNav++;
    }
    ok_int(cNav, 2);

    ok_long(RunRows(L"languageoptions?0411", &Rows), 0);
    ok_int(Rows.Done, TRUE);
    for (i = 0; i < Rows.Count; i++)
    {
        if (!wcscmp(Rows.Title[i], TEST_TIP_NAME))
            bFoundTip = TRUE;
        else if (szUsLayout[0] && !wcscmp(Rows.Title[i], szUsLayout))
            bFoundUs = TRUE;
    }
    ok_int(bFoundTip, TRUE);
    ok_int(bFoundUs, TRUE);
    ok(Rows.Count >= 4 && wcsstr(Rows.Value[Rows.Count - 1], L"(disabled)") == NULL,
       "Remove language should be enabled when 2 languages exist\n");

    ok_int(pInstall(L"0409:00000409",
                    ILOT_CLEANINSTALL | ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
    ok_long(RunRows(L"languageoptions?0409", &Rows), 0);
    ok_int(Rows.Done, TRUE);
    ok(Rows.Count >= 3 && wcsstr(Rows.Value[Rows.Count - 1], L"(disabled)") != NULL,
       "Remove language should be disabled when only 1 language exists\n");

    {
        static const WCHAR DisplayPlusEn[] = L"zh-CN\0en-US\0";
        HKEY hProfile;

        if (RegOpenKeyExW(HKEY_CURRENT_USER, s_szUserProfile, 0, KEY_SET_VALUE, &hProfile) == ERROR_SUCCESS)
        {
            RegSetValueExW(hProfile, L"Languages", 0, REG_MULTI_SZ,
                           (const BYTE *)DisplayPlusEn, sizeof(DisplayPlusEn));
            RegCloseKey(hProfile);
        }
        ok_long(RunRows(L"languageoptions?0804", &Rows), 0);
        ok_int(Rows.Done, TRUE);
        ok(Rows.Count >= 2 && wcsstr(Rows.Value[Rows.Count - 1], L"(disabled)") != NULL,
           "Remove language should be disabled for display-only language with 0 keyboards\n");
        ok_long(RunRows(L"languageoptions?0409", &Rows), 0);
        ok_int(Rows.Done, TRUE);
        ok(Rows.Count >= 3 && wcsstr(Rows.Value[Rows.Count - 1], L"(disabled)") != NULL,
           "Remove language should remain disabled for the last keyboard language\n");
    }

    {
        WCHAR szZhSpec[1024];
        BOOL bFoundZhTip = FALSE;

        BuildAllZhKeyboardTipSpec(szZhSpec, _countof(szZhSpec));
        ok_int(pInstall(szZhSpec,
                        ILOT_CLEANINSTALL | ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
        ok_long(RunRows(L"languageoptions?0804", &Rows), 0);
        ok_int(Rows.Done, TRUE);
        for (i = 0; i < Rows.Count; i++)
        {
            if (!wcscmp(Rows.Title[i], TEST_ZH_NAME1))
                bFoundZhTip = TRUE;
        }
        ok_int(bFoundZhTip, TRUE);
        ok(Rows.Count >= 3 && wcsstr(Rows.Value[0], L"(disabled)") != NULL,
           "Add keyboard should be disabled for Chinese when no uninstalled Chinese TIP exists\n");

        ok_int(RegisterSecondZhProfile(), TRUE);
        ok_int(pInstall(TEST_ZH_ENTRY2, ILOT_UNINSTALL | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
        ok_long(RunRows(L"languageoptions?0804", &Rows), 0);
        ok_int(Rows.Done, TRUE);
        ok(Rows.Count >= 3 && wcsstr(Rows.Value[0], L"(disabled)") == NULL,
           "Add keyboard should be enabled for Chinese when an uninstalled Chinese TIP exists\n");
    }

    BackupKey(s_szUserProfile, L"UserProfile", TRUE);
    BackupKey(s_szPreload, L"Preload", TRUE);
    BackupKey(s_szSubstitutes, L"Substitutes", TRUE);
    BackupKey(s_szAssemblies, L"Assemblies", TRUE);
    BackupKey(s_szSortOrder, L"SortOrder", TRUE);
    BackupKey(s_szUserTip, L"UserTip", TRUE);
    RegDeleteTreeW(HKEY_CURRENT_USER, s_szBackup);
    RegisterTestTip(FALSE);
    CoUninitialize();
}
