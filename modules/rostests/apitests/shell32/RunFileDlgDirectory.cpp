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
static const UINT RunSubmissionMessage = WM_APP + 71;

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
    HWND Dialog;
    BOOL PostAccepted;
    BOOL SubmissionQueued;
    BOOL Submitted;
    BOOL Notified;
};

struct ChildResult
{
    DWORD ProcessId;
    WCHAR Directory[MAX_PATH];
};

static RunSubmission *submission;

static BOOL CALLBACK FindRunDialogWindow(HWND window, LPARAM lparam)
{
    WCHAR className[16];

    if (GetWindow(window, GW_OWNER) == submission->Owner &&
        GetClassNameW(window, className, ARRAYSIZE(className)) &&
        !lstrcmpW(className, L"#32770"))
    {
        *((HWND *)lparam) = window;
        return FALSE;
    }
    return TRUE;
}

static HWND FindRunDialog(HWND owner)
{
    HWND dialog = NULL;
    EnumThreadWindows(GetWindowThreadProcessId(owner, NULL), FindRunDialogWindow, (LPARAM)&dialog);
    return dialog;
}

struct RunComboSearch
{
    HWND Combo;
    HWND ComboEx;
};

static BOOL CALLBACK FindRunComboWindow(HWND window, LPARAM lparam)
{
    WCHAR className[32];
    RunComboSearch *search = (RunComboSearch *)lparam;

    if (!GetClassNameW(window, className, ARRAYSIZE(className)))
        return TRUE;
    if (!lstrcmpW(className, L"ComboBox"))
    {
        search->Combo = window;
        return FALSE;
    }
    if (!lstrcmpW(className, L"ComboBoxEx32"))
        search->ComboEx = window;
    return TRUE;
}

static HWND FindRunCombo(HWND dialog)
{
    RunComboSearch search = {};
    EnumChildWindows(dialog, FindRunComboWindow, (LPARAM)&search);
    return search.Combo ? search.Combo : search.ComboEx;
}

static void TrySubmitCommand(HWND dialog)
{
    HWND combo;

    if (!submission->PostAccepted || submission->Submitted)
        return;
    if (!dialog)
        dialog = submission->Dialog;
    if (!dialog)
        return;

    submission->Dialog = dialog;
    combo = FindRunCombo(dialog);
    if (combo && SetWindowTextW(combo, submission->Command))
        submission->Submitted = PostMessageW(dialog, WM_COMMAND, IDOK, 0);
}

static LRESULT CALLBACK RunDialogCbtProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HCBT_ACTIVATE)
    {
        HWND window = (HWND)wparam;
        WCHAR className[16];
        if (GetWindow(window, GW_OWNER) == submission->Owner &&
            GetClassNameW(window, className, ARRAYSIZE(className)) &&
            !lstrcmpW(className, L"#32770"))
        {
            submission->Dialog = window;
            TrySubmitCommand(window);
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

static LRESULT CALLBACK OwnerProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == RunSubmissionMessage)
    {
        submission->SubmissionQueued = TRUE;
        TrySubmitCommand(submission->Dialog);
        return 0;
    }
    if (message == WM_ENTERIDLE && wparam == MSGF_DIALOGBOX)
    {
        submission->Dialog = (HWND)lparam;
        TrySubmitCommand(submission->Dialog);
        return 0;
    }
    if (message == WM_ENABLE && wparam == FALSE)
    {
        HWND dialog = FindRunDialog(window);
        if (dialog)
            submission->Dialog = dialog;
        TrySubmitCommand(submission->Dialog);
        return 0;
    }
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

static void CheckChildDirectory(PCWSTR path, PCWSTR expected, HANDLE completion, HANDLE release)
{
    DWORD wait = WaitForSingleObject(completion, INFINITE);
    ok(wait == WAIT_OBJECT_0, "Run helper completion wait returned %lu, error %lu\n", wait, GetLastError());
    if (wait != WAIT_OBJECT_0)
    {
        SetEvent(release);
        return;
    }

    HANDLE file = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Run command did not produce a child directory, error %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
    {
        SetEvent(release);
        return;
    }

    ChildResult result = {};
    DWORD read;
    BOOL gotResult = ReadFile(file, &result, sizeof(result), &read, NULL) && read == sizeof(result);
    CloseHandle(file);
    ok(gotResult, "Could not read the child directory\n");
    if (!gotResult)
    {
        SetEvent(release);
        return;
    }

    ok(!lstrcmpiW(result.Directory, expected), "Child directory %ls, expected %ls\n", result.Directory, expected);
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, result.ProcessId);
    ok(process != NULL, "Could not open the Run helper process %lu, error %lu\n", result.ProcessId, GetLastError());
    SetEvent(release);
    if (process)
    {
        DWORD processWait = WaitForSingleObject(process, INFINITE);
        ok(processWait == WAIT_OBJECT_0, "Run helper process wait returned %lu, error %lu\n", processWait, GetLastError());
        if (processWait == WAIT_OBJECT_0)
        {
            DWORD exitCode = 0;
            ok(GetExitCodeProcess(process, &exitCode) && exitCode == 0,
               "Run helper exit code %lu, error %lu\n", exitCode, GetLastError());
        }
        CloseHandle(process);
    }
}

static void CheckDirectory(FN_RunFileDlg run, HWND owner, const char *label, LPCWSTR executable,
                           LPCWSTR directory, UINT flags, LPCWSTR resultPath, LPCWSTR expected)
{
    static LONG Serial;
    ULONG id = InterlockedIncrement(&Serial);
    WCHAR command[MAX_PATH + 160], variable[64], eventName[64], releaseName[64];
    StringCchPrintfW(variable, ARRAYSIZE(variable), L"LIBERNT_RUN_RESULT_%lu_%lu",
                     GetCurrentProcessId(), id);
    StringCchPrintfW(eventName, ARRAYSIZE(eventName), L"LIBERNT_RUN_EVENT_%lu_%lu",
                     GetCurrentProcessId(), id);
    StringCchPrintfW(releaseName, ARRAYSIZE(releaseName), L"LIBERNT_RUN_RELEASE_%lu_%lu",
                     GetCurrentProcessId(), id);

    winetest_push_context("%s", label);
    HANDLE completion = CreateEventW(NULL, TRUE, FALSE, eventName);
    HANDLE release = completion ? CreateEventW(NULL, TRUE, FALSE, releaseName) : NULL;
    ok(completion != NULL && release != NULL, "Could not create the Run synchronization events, error %lu\n", GetLastError());
    BOOL ready = completion && release && SetEnvironmentVariableW(variable, resultPath) &&
                 SUCCEEDED(StringCchPrintfW(command, ARRAYSIZE(command),
                                            L"\"%ls\" --working-directory %ls %ls %ls", executable, variable, eventName, releaseName));
    ok(ready, "Could not prepare the Run command\n");
    if (!ready)
    {
        if (completion)
            CloseHandle(completion);
        if (release)
            CloseHandle(release);
        SetEnvironmentVariableW(variable, NULL);
        winetest_pop_context();
        return;
    }

    RunSubmission state = { owner, command, directory };
    submission = &state;
    state.PostAccepted = PostMessageW(owner, RunSubmissionMessage, 0, 0);
    ok(state.PostAccepted, "Could not post the Run submission, error %lu\n", GetLastError());
    if (state.PostAccepted)
    {
        HHOOK hook = SetWindowsHookExW(WH_CBT, RunDialogCbtProc, NULL, GetCurrentThreadId());
        run(owner, NULL, directory, L"Run working directory", NULL, flags | NoDefault);
        if (hook)
            UnhookWindowsHookEx(hook);
    }
    submission = NULL;
    ok(state.Submitted && state.Notified,
       "Run command did not finish, submitted %d, notified %d\n",
       state.Submitted, state.Notified);
    if (state.Submitted && state.Notified)
        CheckChildDirectory(resultPath, expected, completion, release);
    CloseHandle(release);
    CloseHandle(completion);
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
    HWND owner = CreateWindowW(wc.lpszClassName, NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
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
