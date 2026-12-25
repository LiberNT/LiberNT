/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that running programs are told when a theme changes the light or dark mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>
#include <libernt/colorscheme.h>

#define RECEIVER_CLASS L"LntSchemeReceiver"
#define OWN_CLASS L"LntSchemeOwn"
#define BUSY_CLASS L"LntSchemeBusy"
#define BUSY_READY_CLASS L"LntSchemeBusyReady"
#define BUSY_WINDOWS 6
#define MSG_QUERY (WM_APP + 1)
#define START_LIMIT 15000
#define MODE_UNREAD 0xF
#define QUERY_ANSWERED 0x10
#define SEND_LIMIT 10
#ifndef DWM_BROADCAST_TOTAL_MS
#define DWM_BROADCAST_TOTAL_MS 2000
#endif
/* Windows that do not answer may hold the broadcast up for this long, and no longer */
#define BUSY_LIMIT (DWM_BROADCAST_TOTAL_MS + 1500)

static DWORD Mode = MODE_UNREAD;

static LRESULT CALLBACK
ReceiverProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_SETTINGCHANGE:
            if (lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"))
                Mode = DwmSettingsReadColorScheme();
            break;
        case MSG_QUERY:
            return QUERY_ANSWERED | Mode;
        case WM_CLOSE:
            DestroyWindow(Window);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
Register(PCWSTR Name, WNDPROC Proc)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = Proc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    return RegisterClassW(&Class) != 0;
}

static HWND
Create(PCWSTR Name)
{
    return CreateWindowExW(0, Name, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

/* The program that is told: a process of its own, as every running application is */
START_TEST(lntschemereceiver)
{
    MSG Msg;

    if (!Register(RECEIVER_CLASS, ReceiverProc) || !Create(RECEIVER_CLASS))
        return;
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
}

/* Windows of a program that is busy and does not take any message */
START_TEST(lntschemebusy)
{
    UINT i;

    if (!Register(BUSY_CLASS, DefWindowProcW) || !Register(BUSY_READY_CLASS, DefWindowProcW))
        return;
    for (i = 0; i < BUSY_WINDOWS; i++)
        Create(BUSY_CLASS);
    Create(BUSY_READY_CLASS);
    Sleep(20000);
}

static HANDLE
Start(PCWSTR Test, PCWSTR ReadyClass, HWND *Ready)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONGLONG Limit = GetTickCount64() + START_LIMIT;

    *Ready = NULL;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" %s", Path, Test);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%ls could not be started: %lu\n", Test, GetLastError());
        return NULL;
    }
    CloseHandle(Process.hThread);
    while (!(*Ready = FindWindowW(ReadyClass, NULL)) && GetTickCount64() < Limit)
        Sleep(50);
    ok(*Ready != NULL, "%ls did not show its window\n", Test);
    return Process.hProcess;
}

static LRESULT
Query(HWND Receiver)
{
    LRESULT Result = SendMessageW(Receiver, MSG_QUERY, 0, 0);

    ok(Result & QUERY_ANSWERED, "The receiver did not answer: %lu\n", GetLastError());
    return Result & ~QUERY_ANSWERED;
}

#define SNAP_VALUES 32
#define SNAP_NAME 256

typedef struct _SNAP_VALUE
{
    WCHAR Name[SNAP_NAME];
    DWORD Type, Size;
    BYTE *Data;
} SNAP_VALUE;

static const struct
{
    PCWSTR Key, Value;
} ModeValues[] =
{
    { REACTOS_PERSONALIZE_KEY, L"AppsUseLightTheme" },
    { REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme" },
    { REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME },
};

/* The theme settings as they were before the test, restored exactly after it */
static struct
{
    BOOL KeyExisted, ModePresent[ARRAYSIZE(ModeValues)];
    DWORD Count, ModeValue[ARRAYSIZE(ModeValues)];
    SNAP_VALUE Values[SNAP_VALUES];
} Saved;

static BOOL
TakeSnapshot(VOID)
{
    HKEY Key;
    LONG Error;
    BOOL Complete = FALSE;
    DWORD i;

    for (i = 0; i < ARRAYSIZE(ModeValues); i++)
        Saved.ModePresent[i] = DwmSettingsQueryDword(ModeValues[i].Key, ModeValues[i].Value, &Saved.ModeValue[i]);
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return TRUE;
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Saved.KeyExisted = TRUE;
    for (Saved.Count = 0; Saved.Count < SNAP_VALUES; Saved.Count++)
    {
        SNAP_VALUE *Value = &Saved.Values[Saved.Count];
        DWORD NameSize = SNAP_NAME;

        Error = RegEnumValueW(Key, Saved.Count, Value->Name, &NameSize, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
        {
            Complete = TRUE;
            break;
        }
        if (Error != ERROR_SUCCESS || RegQueryValueExW(Key, Value->Name, NULL, &Value->Type, NULL, &Value->Size) != ERROR_SUCCESS)
            break;
        Value->Data = HeapAlloc(GetProcessHeap(), 0, Value->Size ? Value->Size : 1);
        if (!Value->Data || RegQueryValueExW(Key, Value->Name, NULL, &Value->Type, Value->Data, &Value->Size) != ERROR_SUCCESS)
            break;
    }
    RegCloseKey(Key);
    return Complete;
}

static BOOL
RestoreSnapshot(VOID)
{
    BOOL Restored = TRUE;
    WCHAR Name[SNAP_NAME];
    DWORD i, NameSize;
    HKEY Key;
    LONG Error;

    if (!Saved.KeyExisted)
    {
        Error = RegDeleteTreeW(HKEY_CURRENT_USER, LNT_THEME_KEY);
        Restored = Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND;
    }
    else if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        for (;;)
        {
            NameSize = ARRAYSIZE(Name);
            if (RegEnumValueW(Key, 0, Name, &NameSize, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (RegDeleteValueW(Key, Name) != ERROR_SUCCESS)
            {
                Restored = FALSE;
                break;
            }
        }
        for (i = 0; i < Saved.Count; i++)
        {
            Error = RegSetValueExW(Key, Saved.Values[i].Name, 0, Saved.Values[i].Type, Saved.Values[i].Data, Saved.Values[i].Size);
            Restored = Restored && Error == ERROR_SUCCESS;
        }
        RegCloseKey(Key);
    }
    else
        Restored = FALSE;
    for (i = 0; i < ARRAYSIZE(ModeValues); i++)
    {
        if (Saved.ModePresent[i])
            Restored = Restored && DwmSettingsSetDword(ModeValues[i].Key, ModeValues[i].Value, Saved.ModeValue[i]) == ERROR_SUCCESS;
        else
            RegDeleteKeyValueW(HKEY_CURRENT_USER, ModeValues[i].Key, ModeValues[i].Value);
    }
    for (i = 0; i < Saved.Count; i++)
        HeapFree(GetProcessHeap(), 0, Saved.Values[i].Data);
    return Restored;
}

START_TEST(lntscheme)
{
    static const struct
    {
        PCWSTR Theme;
        DWORD Mode;
    } Steps[] =
    {
        { L"org.libernt.earzudark", DWM_COLOR_SCHEME_DARK },
        { L"org.libernt.earzu", DWM_COLOR_SCHEME_LIGHT },
        { L"org.kde.breezedark.desktop", DWM_COLOR_SCHEME_DARK },
        { L"org.kde.breeze.desktop", DWM_COLOR_SCHEME_LIGHT },
    };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HANDLE Receiver, Busy;
    HWND Window, Ready, Own;
    HRESULT Result;
    UINT i, Sends;

    if (!pApply)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (!TakeSnapshot())
    {
        skip("The theme settings could not be read, so the test does not change them\n");
        return;
    }
    Receiver = Start(L"lntschemereceiver", RECEIVER_CLASS, &Window);
    if (Receiver && Window)
    {
        DWORD Owner = 0;

        GetWindowThreadProcessId(Window, &Owner);
        ok(Owner == GetProcessId(Receiver), "the receiver window belongs to process %lu, not to the receiver\n", Owner);
        if (Owner != GetProcessId(Receiver))
            Window = NULL;
    }
    Busy = Start(L"lntschemebusy", BUSY_READY_CLASS, &Ready);
    /* The system counts a window as hung after 5 s, so the busy windows are only met at first */
    if (Busy && Ready)
    {
        const ULONGLONG Begin = GetTickCount64(), Elapsed = (DwmSettingsBroadcastColorScheme(), GetTickCount64() - Begin);

        ok(Elapsed <= BUSY_LIMIT, "Windows that do not answer held the broadcast up for %I64u ms\n", Elapsed);
    }
    if (Busy)
    {
        TerminateProcess(Busy, 0);
        CloseHandle(Busy);
    }

    /* A window of the calling thread is told without a time limit, so its result does not depend on the speed */
    Own = Register(OWN_CLASS, ReceiverProc) ? Create(OWN_CLASS) : NULL;
    ok(Own != NULL, "The window of the test could not be created: %lu\n", GetLastError());

    for (i = 0; Own && Receiver && Window && i < ARRAYSIZE(Steps); i++)
    {
        LRESULT Read;

        Mode = MODE_UNREAD;
        Result = pApply(Steps[i].Theme);
        ok(Result == S_OK, "%ls could not be applied: 0x%08lx\n", Steps[i].Theme, Result);
        ok(DwmSettingsReadColorScheme() == Steps[i].Mode, "%ls did not set mode %lu\n", Steps[i].Theme, Steps[i].Mode);
        ok(Mode == Steps[i].Mode, "%ls: the window of the test last read mode %lu instead of %lu\n", Steps[i].Theme, Mode,
           Steps[i].Mode);

        /* A program that is too slow loses the message and keeps its old mode, so it is told again */
        for (Sends = 0; (Read = Query(Window)) != (LRESULT)Steps[i].Mode && Sends < SEND_LIMIT; Sends++)
            DwmSettingsBroadcastColorScheme();
        if (Sends)
            trace("%ls: the running program was told again %u times\n", Steps[i].Theme, Sends);
        ok(Read == (LRESULT)Steps[i].Mode, "%ls: the running program last read mode %ld instead of %lu\n",
           Steps[i].Theme, (LONG)Read, Steps[i].Mode);
    }
    if (Own)
        DestroyWindow(Own);

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Receiver)
    {
        WaitForSingleObject(Receiver, 5000);
        CloseHandle(Receiver);
    }
    ok(RestoreSnapshot(), "The theme settings could not be restored\n");
}
