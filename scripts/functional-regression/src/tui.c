/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise console applications through real console input and output
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <wchar.h>
#include <windows.h>

#define LIMIT_MS 6000
#define LINES 4096

typedef struct
{
    HANDLE process, in, out;
    BOOL attached;
} Console;

static DWORD detail;
static DWORD exit_status;
static char content[LINES * 12];
static WCHAR sample_path[MAX_PATH];

static BOOL
failed(DWORD error)
{
    detail = error;
    return FALSE;
}

static BOOL
start(Console *c, const WCHAR *name, const WCHAR *args)
{
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    WCHAR program[MAX_PATH + 16], line[3 * MAX_PATH];
    UINT n = GetSystemDirectoryW(program, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return failed(n ? ERROR_BUFFER_OVERFLOW : GetLastError());
    wcscat(program, L"\\");
    wcscat(program, name);
    if (swprintf(line, ARRAYSIZE(line), L"\"%ls\" %ls", program, args) < 0)
        return failed(ERROR_BUFFER_OVERFLOW);
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNOACTIVATE;
    if (!CreateProcessW(program, line, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
        return failed(GetLastError());
    CloseHandle(pi.hThread);
    c->process = pi.hProcess;
    DWORD begin = GetTickCount();
    while (!AttachConsole(pi.dwProcessId))
    {
        DWORD err = GetLastError();
        if (WaitForSingleObject(c->process, 30) != WAIT_TIMEOUT || GetTickCount() - begin >= LIMIT_MS)
            return failed(err);
    }
    c->attached = TRUE;
    c->in = CreateFileW(
        L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (c->in == INVALID_HANDLE_VALUE)
        return failed(GetLastError());
    c->out = CreateFileW(
        L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (c->out == INVALID_HANDLE_VALUE)
        return failed(GetLastError());
    return TRUE;
}

static BOOL
finish(Console *c)
{
    DWORD result = WaitForSingleObject(c->process, LIMIT_MS);
    if (result != WAIT_OBJECT_0)
        return failed(result == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError());
    if (!GetExitCodeProcess(c->process, &exit_status))
        return failed(GetLastError());
    return exit_status == 0 || failed(ERROR_PROCESS_ABORTED);
}

static BOOL
release(Console *c)
{
    if (c->process)
    {
        if (WaitForSingleObject(c->process, 0) == WAIT_TIMEOUT)
        {
            TerminateProcess(c->process, 1);
            WaitForSingleObject(c->process, 1000);
        }
        CloseHandle(c->process);
    }
    if (c->in && c->in != INVALID_HANDLE_VALUE)
        CloseHandle(c->in);
    if (c->out && c->out != INVALID_HANDLE_VALUE)
        CloseHandle(c->out);
    if (c->attached && !FreeConsole())
        return failed(GetLastError());
    ZeroMemory(c, sizeof(*c));
    return TRUE;
}

static BOOL
keys(Console *c, const WCHAR *text)
{
    INPUT_RECORD rec[80] = {0};
    DWORD n = 0, done;
    while (*text)
    {
        WCHAR ch = *text++;
        if (n + 2 > ARRAYSIZE(rec))
            return failed(ERROR_BUFFER_OVERFLOW);
        rec[n].EventType = KEY_EVENT;
        KEY_EVENT_RECORD *k = &rec[n].Event.KeyEvent;
        k->bKeyDown = TRUE;
        k->wRepeatCount = 1;
        k->uChar.UnicodeChar = ch;
        if (ch == L'%')
        {
            k->wVirtualKeyCode = '5';
            k->dwControlKeyState = SHIFT_PRESSED;
        }
        else if (ch >= L'a' && ch <= L'z')
            k->wVirtualKeyCode = (WORD)(ch - L'a' + 'A');
        else
            k->wVirtualKeyCode = ch;
        k->wVirtualScanCode = (WORD)MapVirtualKeyW(k->wVirtualKeyCode, MAPVK_VK_TO_VSC);
        rec[n + 1] = rec[n];
        rec[n + 1].Event.KeyEvent.bKeyDown = FALSE;
        n += 2;
    }
    if (!WriteConsoleInputW(c->in, rec, n, &done))
        return failed(GetLastError());
    return done == n || failed(ERROR_WRITE_FAULT);
}

static BOOL
scan(Console *c, const WCHAR *needle, BOOL *found)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(c->out, &info))
        return failed(GetLastError());
    *found = FALSE;
    for (int y = info.srWindow.Bottom; y >= info.srWindow.Top; --y)
    {
        WCHAR row[129];
        COORD pos = {0, (SHORT)y};
        DWORD len = min((DWORD)info.dwSize.X, 128u), count;
        if (!ReadConsoleOutputCharacterW(c->out, row, len, pos, &count))
            return failed(GetLastError());
        if (count > len)
            return failed(ERROR_INVALID_DATA);
        row[count] = 0;
        if (wcsstr(row, needle))
        {
            *found = TRUE;
            break;
        }
    }
    return TRUE;
}

static BOOL
wait_text(Console *c, const WCHAR *needle)
{
    DWORD begin = GetTickCount();
    do
    {
        BOOL found;
        if (WaitForSingleObject(c->process, 0) != WAIT_TIMEOUT)
        {
            GetExitCodeProcess(c->process, &exit_status);
            return failed(ERROR_PROCESS_ABORTED);
        }
        if (!scan(c, needle, &found))
            return FALSE;
        if (found)
            return TRUE;
        Sleep(40);
    } while (GetTickCount() - begin < LIMIT_MS);
    return failed(ERROR_TIMEOUT);
}

static BOOL
make_sample(void)
{
    WCHAR dir[MAX_PATH];
    DWORD written, size = 0, n = GetTempPathW(ARRAYSIZE(dir), dir);
    if (!n || n >= ARRAYSIZE(dir) || n > MAX_PATH - 36)
        return failed(n ? ERROR_BUFFER_OVERFLOW : GetLastError());
    WCHAR path[MAX_PATH];
    if (swprintf(
            path, ARRAYSIZE(path), L"%lslnttui-%08lx-%08lx.txt", dir, (unsigned long)GetCurrentProcessId(),
            (unsigned long)GetTickCount()) < 0)
        return failed(ERROR_BUFFER_OVERFLOW);
    for (int i = 1; i <= LINES; ++i)
        size += (DWORD)sprintf(content + size, "TUI%05d\r\n", i);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return failed(GetLastError());
    wcscpy(sample_path, path);
    BOOL ok = WriteFile(file, content, size, &written, NULL);
    DWORD err = ok ? ERROR_WRITE_FAULT : GetLastError();
    if (!CloseHandle(file) && ok)
        return failed(GetLastError());
    return (ok && written == size) || failed(err);
}

static const char *
run_cmd(Console *c)
{
    if (!SetEnvironmentVariableW(L"PROMPT", L"TUI$G") || !SetEnvironmentVariableW(L"TUI", L"REPLY7421"))
    {
        failed(GetLastError());
        return "cmd_env";
    }
    if (!start(c, L"cmd.exe", L"/d"))
        return "cmd_launch";
    if (!wait_text(c, L"TUI>"))
        return "cmd_prompt";
    if (!keys(c, L"echo %tui%\r"))
        return "cmd_input";
    if (!wait_text(c, L"REPLY7421"))
        return "cmd_expansion";
    if (!keys(c, L"exit 0\r") || !finish(c))
        return "cmd_exit";
    return NULL;
}

static const char *
run_pager(Console *c, int *rows)
{
    WCHAR args[MAX_PATH + 16], first[20], second[20];
    CONSOLE_SCREEN_BUFFER_INFO info;
    BOOL found;
    SetEnvironmentVariableW(L"MORE", NULL);
    if (!make_sample())
        return "pager_file";
    if (swprintf(args, ARRAYSIZE(args), L"/E \"%ls\"", sample_path) < 0)
        return "pager_args";
    if (!start(c, L"more.com", args))
        return "pager_launch";
    if (!GetConsoleScreenBufferInfo(c->out, &info))
    {
        failed(GetLastError());
        return "pager_geometry";
    }
    *rows = info.srWindow.Bottom - info.srWindow.Top;
    if (*rows < 5 || *rows * 3 >= LINES || info.dwSize.X < 20)
        return "pager_unsupported_geometry";
    swprintf(first, ARRAYSIZE(first), L"TUI%05d", *rows - 1);
    swprintf(second, ARRAYSIZE(second), L"TUI%05d", *rows + *rows / 2);
    if (!wait_text(c, first))
        return "pager_page1";
    if (WaitForSingleObject(c->process, 100) != WAIT_TIMEOUT)
        return "pager_early_exit";
    if (!scan(c, second, &found))
        return "pager_read";
    if (found)
        return "pager_did_not_pause";
    if (!keys(c, L" "))
        return "pager_space";
    if (!wait_text(c, second))
        return "pager_page2";
    if (!keys(c, L"q") || !finish(c))
        return "pager_quit";
    return NULL;
}

int
wmain(int argc, WCHAR **argv)
{
    BOOL cmd = TRUE, pager = TRUE;
    BOOL cmd_ok = FALSE, pager_ok = FALSE;
    Console c = {0};
    DWORD mode, written;
    HANDLE log = GetStdHandle(STD_OUTPUT_HANDLE);
    BOOL terminal = GetConsoleMode(log, &mode);
    const char *error = NULL;
    int rows = 0;
    char result[384];

    if (argc == 2 && !wcscmp(argv[1], L"--cmd-only"))
        pager = FALSE;
    else if (argc == 2 && !wcscmp(argv[1], L"--pager-only"))
        cmd = FALSE;
    else if (argc != 1)
    {
        puts("TUI FAIL invalid_arguments");
        return 2;
    }
    if (!terminal &&
        !DuplicateHandle(GetCurrentProcess(), log, GetCurrentProcess(), &log, 0, FALSE, DUPLICATE_SAME_ACCESS))
    {
        puts("TUI FAIL log_handle");
        return 1;
    }
    FreeConsole();
    if (cmd)
    {
        error = run_cmd(&c);
        if (!release(&c) && !error)
            error = "cmd_cleanup";
        cmd_ok = !error;
    }
    if (pager && !error)
    {
        error = run_pager(&c, &rows);
        if (!release(&c) && !error)
            error = "pager_cleanup";
        pager_ok = !error;
    }
    if (sample_path[0] && !DeleteFileW(sample_path) && !error)
    {
        detail = GetLastError();
        error = "pager_remove";
    }
    if (terminal)
    {
        if (!AttachConsole(ATTACH_PARENT_PROCESS))
            return 1;
        log = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    int len = snprintf(
        result, sizeof(result), "TUI CHECK cmd=%s pager=%s rows=%d win32=%lu exit=%lu\r\nTUI %s%s\r\n",
        !cmd     ? "skip"
        : cmd_ok ? "ok"
                 : "failed",
        !pager           ? "skip"
        : pager_ok       ? "ok"
        : cmd && !cmd_ok ? "pending"
                         : "failed",
        rows, (unsigned long)detail, (unsigned long)exit_status, error ? "FAIL " : "PASS", error ? error : "");
    BOOL sent = len > 0 && len < (int)sizeof(result) && WriteFile(log, result, (DWORD)len, &written, NULL) &&
                written == (DWORD)len;
    CloseHandle(log);
    return error || !sent ? 1 : 0;
}
