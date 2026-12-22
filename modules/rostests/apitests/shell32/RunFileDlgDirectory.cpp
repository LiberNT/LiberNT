/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <commctrl.h>
#include <shlwapi.h>
#include <strsafe.h>

typedef void (WINAPI *FN_RunFileDlg)(HWND, HICON, LPCWSTR, LPCWSTR, LPCWSTR, UINT);

static const UINT CalcDirectory = 0x04;
static const UINT NoDefault = 0x02;
static const UINT Validate = (UINT)-510;

struct RunNotice
{
    NMHDR Header;
    LPCWSTR File;
    LPCWSTR Directory;
    UINT Show;
};

struct RunSubmission
{
    HWND Owner;
    LPCWSTR Command;
    LPCWSTR Directory;
    UINT_PTR Timer;
    DWORD Started;
    BOOL Submitted;
    BOOL Notified;
    BOOL TimedOut;
};

struct ChildResult
{
    DWORD ProcessId;
    WCHAR Directory[MAX_PATH];
};

static RunSubmission *submission;

static LRESULT CALLBACK OwnerProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NOTIFY)
    {
        const RunNotice *notice = (const RunNotice *)lparam;
        if (notice->Header.code == Validate)
        {
            LPCWSTR directory = submission->Directory;
            submission->Notified = TRUE;
            trace("Validation file %ls\n", notice->File);
            if (directory)
                ok(notice->Directory && !lstrcmpiW(notice->Directory, directory),
                   "Validation directory %ls, expected %ls\n", notice->Directory, directory);
            else
                ok(notice->Directory == NULL, "Validation directory should be NULL, got %ls\n", notice->Directory);
            return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static BOOL CALLBACK FindRunDialog(HWND window, LPARAM result)
{
    WCHAR name[32];

    if (GetWindow(window, GW_OWNER) == submission->Owner && IsWindowVisible(window) &&
        GetClassNameW(window, name, ARRAYSIZE(name)) && !lstrcmpW(name, L"#32770"))
    {
        *(HWND *)result = window;
        return FALSE;
    }
    return TRUE;
}

static void CALLBACK SubmitCommand(HWND, UINT, UINT_PTR timer, DWORD)
{
    HWND dialog = NULL;

    if (timer != submission->Timer || submission->TimedOut)
        return;
    if (GetTickCount() - submission->Started >= 15000)
    {
        submission->TimedOut = TRUE;
        PostQuitMessage(0);
        return;
    }
    if (submission->Submitted)
        return;

    EnumThreadWindows(GetCurrentThreadId(), FindRunDialog, (LPARAM)&dialog);
    HWND combo = dialog ? FindWindowExW(dialog, NULL, WC_COMBOBOXW, NULL) : NULL;
    if (combo && SetWindowTextW(combo, submission->Command))
        submission->Submitted = PostMessageW(dialog, WM_COMMAND, IDOK, 0);
}

static void CheckChildDirectory(PCWSTR path, PCWSTR expected)
{
    HANDLE file = INVALID_HANDLE_VALUE;
    for (int i = 0; i != 100; ++i)
    {
        file = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE)
            break;
        Sleep(50);
    }
    ok(file != INVALID_HANDLE_VALUE, "Run command did not produce a child directory\n");
    if (file == INVALID_HANDLE_VALUE)
        return;

    ChildResult result = {};
    DWORD read;
    BOOL gotResult = ReadFile(file, &result, sizeof(result), &read, NULL) && read == sizeof(result);
    CloseHandle(file);
    ok(gotResult, "Could not read the child directory\n");
    if (!gotResult)
        return;

    ok(!lstrcmpiW(result.Directory, expected), "Child directory %ls, expected %ls\n", result.Directory, expected);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, result.ProcessId);
    if (process)
    {
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
    }
}

static void CheckDirectory(FN_RunFileDlg run, HWND owner, const char *label, LPCWSTR executable,
                           LPCWSTR directory, UINT flags, LPCWSTR resultPath, LPCWSTR expected)
{
    WCHAR command[MAX_PATH + 96], variable[64];
    StringCchPrintfW(variable, ARRAYSIZE(variable), L"LIBERNT_RUN_RESULT_%lu_%lu",
                     GetCurrentProcessId(), GetTickCount());

    winetest_push_context("%s", label);
    BOOL ready = SetEnvironmentVariableW(variable, resultPath) &&
                 SUCCEEDED(StringCchPrintfW(command, ARRAYSIZE(command),
                                            L"\"%ls\" --working-directory %ls", executable, variable));
    ok(ready, "Could not prepare the Run command\n");
    if (!ready)
    {
        SetEnvironmentVariableW(variable, NULL);
        winetest_pop_context();
        return;
    }
    RunSubmission state = { owner, command, directory, 0, GetTickCount() };
    submission = &state;
    state.Timer = SetTimer(NULL, 0, 50, SubmitCommand);
    ok(state.Timer != 0, "Could not start the Run test timer, error %lu\n", GetLastError());
    if (state.Timer)
    {
        run(owner, NULL, directory, L"Run working directory", NULL, flags | NoDefault);
        KillTimer(NULL, state.Timer);
        if (state.TimedOut)
        {
            MSG message;
            PeekMessageW(&message, NULL, WM_QUIT, WM_QUIT, PM_REMOVE);
        }
    }
    submission = NULL;
    ok(state.Submitted && state.Notified && !state.TimedOut,
       "Run command did not finish, submitted %d, notified %d, timed out %d\n",
       state.Submitted, state.Notified, state.TimedOut);
    if (state.Submitted && state.Notified && !state.TimedOut)
        CheckChildDirectory(resultPath, expected);
    SetEnvironmentVariableW(variable, NULL);
    DeleteFileW(resultPath);
    winetest_pop_context();
}

START_TEST(RunFileDlgDirectory)
{
    HMODULE shell = LoadLibraryW(L"shell32.dll");
    FN_RunFileDlg run = shell ? (FN_RunFileDlg)GetProcAddress(shell, MAKEINTRESOURCEA(61)) : NULL;
    ok(run != NULL, "RunFileDlg is not exported\n");
    if (!run)
    {
        if (shell)
            FreeLibrary(shell);
        return;
    }

    WCHAR helper[MAX_PATH], temp[MAX_PATH], system[MAX_PATH], testdir[MAX_PATH];
    WCHAR child[MAX_PATH], output[MAX_PATH], key[MAX_PATH];
    DWORD moduleLength = GetModuleFileNameW(NULL, helper, ARRAYSIZE(helper));
    DWORD tempLength = GetTempPathW(ARRAYSIZE(temp), temp);
    UINT systemLength = GetSystemDirectoryW(system, ARRAYSIZE(system));
    BOOL paths = moduleLength && moduleLength < ARRAYSIZE(helper) &&
                 PathRemoveFileSpecW(helper) && PathAppendW(helper, L"testdata\\folder_execute_helper.exe") &&
                 tempLength && tempLength < ARRAYSIZE(temp) &&
                 systemLength && systemLength < ARRAYSIZE(system) &&
                 SUCCEEDED(StringCchPrintfW(testdir, ARRAYSIZE(testdir), L"%lsRunDirectory%lu%lu",
                                           temp, GetCurrentProcessId(), GetTickCount())) &&
                 SUCCEEDED(StringCchPrintfW(child, ARRAYSIZE(child), L"%ls\\Run directory test.exe", testdir)) &&
                 SUCCEEDED(StringCchPrintfW(output, ARRAYSIZE(output), L"%ls\\directory.bin", testdir));
    ok(paths, "Could not form the Run test paths\n");
    BOOL created = paths && CreateDirectoryW(testdir, NULL);
    ok(created, "Could not create the Run test directory, error %lu\n", GetLastError());
    if (!created)
    {
        FreeLibrary(shell);
        return;
    }

    BOOL copied = CopyFileW(helper, child, TRUE);
    ok(copied, "Could not copy the Run child executable, error %lu\n", GetLastError());
    BOOL runnable = copied && SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL);
    ok(runnable, "Could not set the Run child attributes, error %lu\n", GetLastError());

    WNDCLASSW wc = {};
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpfnWndProc = OwnerProc;
    wc.lpszClassName = L"RunFileDlgDirectoryTest";
    RegisterClassW(&wc);
    HWND owner = CreateWindowW(wc.lpszClassName, NULL, WS_OVERLAPPED | WS_DISABLED,
                               0, 0, 40, 40, NULL, NULL, wc.hInstance, NULL);
    ok(owner != NULL, "Could not create the Run owner, error %lu\n", GetLastError());

    StringCchPrintfW(key, ARRAYSIZE(key), L"Software\\LiberNT Run directory %lu %lu",
                     GetCurrentProcessId(), GetTickCount());
    HKEY profile;
    LONG error = RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_ALL_ACCESS, NULL, &profile, NULL);
    ok_long(error, ERROR_SUCCESS);
    if (error == ERROR_SUCCESS)
    {
        error = RegOverridePredefKey(HKEY_CURRENT_USER, profile);
        ok_long(error, ERROR_SUCCESS);
        if (error == ERROR_SUCCESS)
        {
            if (runnable && owner)
            {
                WCHAR previous[MAX_PATH];
                DWORD previousLength = GetCurrentDirectoryW(ARRAYSIZE(previous), previous);
                BOOL selected = previousLength && previousLength < ARRAYSIZE(previous) &&
                                SetCurrentDirectoryW(system);
                ok(selected, "Could not select the caller's directory, error %lu\n", GetLastError());
                if (selected)
                {
                    CheckDirectory(run, owner, "calculate directory", child, NULL, CalcDirectory, output, testdir);
                    CheckDirectory(run, owner, "supplied directory", child, system, CalcDirectory, output, testdir);
                    CheckDirectory(run, owner, "default flags", child, NULL, 0, output, testdir);
                    CheckDirectory(run, owner, "relative to supplied directory", L".\\Run directory test.exe",
                                   testdir, 0, output, testdir);
                    WCHAR variable[64], reference[68];
                    StringCchPrintfW(variable, ARRAYSIZE(variable), L"LIBERNT_RUN_DIRECTORY_%lu_%lu",
                                     GetCurrentProcessId(), GetTickCount());
                    StringCchPrintfW(reference, ARRAYSIZE(reference), L"%%%ls%%", variable);
                    BOOL set = SetEnvironmentVariableW(variable, child);
                    ok(set, "Could not set the fixture environment variable, error %lu\n", GetLastError());
                    if (set)
                    {
                        CheckDirectory(run, owner, "expanded path", reference, NULL,
                                       CalcDirectory, output, testdir);
                        SetEnvironmentVariableW(variable, NULL);
                    }
                    ok(SetCurrentDirectoryW(previous), "Could not restore the caller's directory, error %lu\n",
                       GetLastError());
                }
            }
            ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
        }
        RegCloseKey(profile);
        ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, key), ERROR_SUCCESS);
    }

    if (owner)
        DestroyWindow(owner);
    if (copied)
        ok(DeleteFileW(child), "Could not delete the Run child, error %lu\n", GetLastError());
    ok(RemoveDirectoryW(testdir), "Could not remove the Run test directory, error %lu\n", GetLastError());
    FreeLibrary(shell);
}
