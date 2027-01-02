/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive one GUI application through lifecycle checks
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

int
scenario(DWORD pid, HWND main_window, HANDLE process, const wchar_t *path, DWORD timeout_ms);

static DWORD timeout_ms = 8000, cycles = 2, observe_ms = 700, expected = 0;
static BOOL passive = FALSE;
static const WCHAR *want_class = NULL, *script = NULL;
static PROCESS_INFORMATION app;
static HWND main_window;
static WCHAR fullpath[32768], command[32768], jobbuf[32768], *jobargs[256];
static char jobbytes[65536];

static void
usage(void)
{
    puts("guitest [--cycles N] [--observe-ms N] [--timeout-ms N] [--passive]\n"
         "        [--class NAME] [--exit-code N] [--script FILE] EXE [app arguments]\n"
         "guitest --job UTF8-FILE    One literal argument per line\n"
         "Use in a disposable interactive test session. Only the launched PID is controlled.");
}
static int
number(const WCHAR *s, DWORD lo, DWORD hi, DWORD *out)
{
    WCHAR *end;
    unsigned long val = wcstoul(s, &end, 10);
    if (!*s || *end || *s == L'-' || val < lo || val > hi)
        return 0;
    *out = (DWORD)val;
    return 1;
}
static int
readjob(const WCHAR *path)
{
    FILE *f = _wfopen(path, L"rb");
    size_t n;
    int count = 1;
    if (!f)
        return 0;
    n = fread(jobbytes, 1, sizeof(jobbytes), f);
    int bad = ferror(f);
    fclose(f);
    if (bad || !n || n >= sizeof(jobbytes) || memchr(jobbytes, 0, n))
        return 0;
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, jobbytes, (int)n, jobbuf, 32767);
    if (!len)
        return 0;
    jobbuf[len] = 0;
    WCHAR *p = jobbuf + (*jobbuf == 0xfeff);
    while (*p)
    {
        if (count >= 256)
            return 0;
        jobargs[count++] = p;
        WCHAR *e = wcschr(p, L'\n');
        if (!e)
            break;
        if (e > p && e[-1] == L'\r')
            e[-1] = 0;
        *e = 0;
        p = e + 1;
    }
    return count;
}
static int
make_command(int argc, WCHAR **args)
{
    WCHAR *p = command;
#define PUT(x)                                                                                                         \
    do                                                                                                                 \
    {                                                                                                                  \
        if (p >= command + 32767)                                                                                      \
            return 0;                                                                                                  \
        *p++ = (x);                                                                                                    \
    } while (0)
    for (int i = 0; i < argc; i++)
    {
        const WCHAR *s = i ? args[i] : fullpath;
        if (i)
            PUT(L' ');
        if (*s && !wcspbrk(s, L" \t\""))
        {
            while (*s)
                PUT(*s++);
            continue;
        }
        PUT(L'"');
        for (;;)
        {
            unsigned slashes = 0;
            while (*s == L'\\')
            {
                ++slashes;
                ++s;
            }
            if (!*s || *s == L'"')
                slashes *= 2;
            for (unsigned j = 0; j < slashes; j++)
                PUT(L'\\');
            if (!*s)
                break;
            if (*s == L'"')
                PUT(L'\\');
            PUT(*s++);
        }
        PUT(L'"');
    }
    *p = 0;
#undef PUT
    return 1;
}
static BOOL
alive(void)
{
    return WaitForSingleObject(app.hProcess, 0) == WAIT_TIMEOUT;
}
static BOOL
owned(HWND w)
{
    DWORD pid = 0;
    return w && GetWindowThreadProcessId(w, &pid) && pid == app.dwProcessId && alive();
}
typedef struct
{
    HWND best;
    ULONGLONG score;
} SEARCH;
static BOOL CALLBACK
candidate(HWND w, LPARAM data)
{
    SEARCH *s = (SEARCH *)data;
    WCHAR c[256] = {0};
    RECT r;
    if (!IsWindowVisible(w) || !owned(w) || !GetWindowRect(w, &r))
        return TRUE;
    if (!GetClassNameW(w, c, 256) || (want_class && lstrcmpiW(c, want_class)))
        return TRUE;
    if (!want_class && (!lstrcmpiW(c, L"tooltips_class32") || !lstrcmpW(c, L"#32768")))
        return TRUE;
    if (r.right <= r.left || r.bottom <= r.top)
        return TRUE;
    ULONGLONG score = (ULONGLONG)(r.right - r.left) * (r.bottom - r.top);
    if (!GetWindow(w, GW_OWNER))
        score += (1ULL << 44);
    if (IsWindowEnabled(w))
        score += (1ULL << 46);
    if (score > s->score)
    {
        s->best = w;
        s->score = score;
    }
    return TRUE;
}
static HWND
find_window(void)
{
    SEARCH s = {0};
    EnumWindows(candidate, (LPARAM)&s);
    return s.best;
}
static BOOL
ping(DWORD limit)
{
    DWORD_PTR unused = 0;
    return owned(main_window) &&
           SendMessageTimeoutW(
               main_window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT, limit, &unused) != 0;
}
static BOOL
startup(void)
{
    DWORD start = GetTickCount(), unchanged = start;
    do
    {
        if (!alive())
            return FALSE;
        HWND best = find_window();
        DWORD now = GetTickCount();
        if (best != main_window)
        {
            main_window = best;
            unchanged = now;
        }
        if (best && now - unchanged >= observe_ms && ping(250))
            return TRUE;
        if (WaitForSingleObject(app.hProcess, 40) != WAIT_TIMEOUT)
            break;
    } while (GetTickCount() - start < timeout_ms);
    return FALSE;
}
static void
sample(DWORD i)
{
    DWORD h = 0;
    BOOL got = GetProcessHandleCount(app.hProcess, &h);
    DWORD g = GetGuiResources(app.hProcess, GR_GDIOBJECTS);
    DWORD u = GetGuiResources(app.hProcess, GR_USEROBJECTS);
    printf(
        "SAMPLE cycle=%lu handles=%ld gdi=%lu user=%lu\n", (unsigned long)i, got ? (long)h : -1L, (unsigned long)g,
        (unsigned long)u);
}
static BOOL
await_state(BOOL minimized, const RECT *initial)
{
    DWORD start = GetTickCount();
    do
    {
        if (!owned(main_window))
            return FALSE;
        if (initial)
        {
            RECT r;
            if (GetWindowRect(main_window, &r) && (r.right - r.left != initial->right - initial->left ||
                                                   r.bottom - r.top != initial->bottom - initial->top))
                return TRUE;
        }
        else if (!!IsIconic(main_window) == !!minimized)
            return TRUE;
        if (WaitForSingleObject(app.hProcess, 25) != WAIT_TIMEOUT)
            break;
    } while (GetTickCount() - start < timeout_ms);
    return FALSE;
}
static const char *
exercise(void)
{
    const UINT flags = SWP_ASYNCWINDOWPOS | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    for (DWORD i = 1; i <= cycles; i++)
    {
        if (!ping(timeout_ms))
            return "no_response";
        LONG style = GetWindowLongW(main_window, GWL_STYLE);
        if (!passive && (style & WS_THICKFRAME) && !IsZoomed(main_window) && !IsIconic(main_window))
        {
            RECT r, r2;
            if (!GetWindowRect(main_window, &r))
                return "geometry";
            int w = r.right - r.left, h = r.bottom - r.top;
            if (!owned(main_window) ||
                !SetWindowPos(main_window, NULL, 0, 0, w + (w > 800 ? -37 : 37), h + (h > 600 ? -23 : 23), flags))
                return "resize_request";
            if (!await_state(FALSE, &r) || !ping(timeout_ms))
                return "resize_unobserved";
            if (!GetWindowRect(main_window, &r2) || !owned(main_window) ||
                !SetWindowPos(main_window, NULL, 0, 0, w, h, flags))
                return "restore_size_request";
            if (!await_state(FALSE, &r2) || !ping(timeout_ms))
                return "restore_size_unobserved";
            RECT restored;
            if (!GetWindowRect(main_window, &restored) || restored.right - restored.left != w ||
                restored.bottom - restored.top != h)
                return "restore_size_mismatch";
            puts("ACTION resize_restore");
        }
        if (!passive && (style & WS_MINIMIZEBOX) && !IsIconic(main_window))
        {
            if (!owned(main_window) || !ShowWindowAsync(main_window, SW_MINIMIZE) || !await_state(TRUE, NULL))
                return "minimize_unobserved";
            if (!owned(main_window) || !ShowWindowAsync(main_window, SW_RESTORE) || !await_state(FALSE, NULL))
                return "restore_unobserved";
            puts("ACTION minimize_restore");
        }
        if (!owned(main_window) || (!passive && !InvalidateRect(main_window, NULL, FALSE)) || !ping(timeout_ms))
            return "repaint_no_response";
        sample(i);
    }
    return NULL;
}
static const char *
probe(void)
{
    DWORD result = 0;
    if (!startup())
        return alive() ? "no_responsive_window" : "early_exit";
    printf("READY pid=%lu\n", (unsigned long)app.dwProcessId);
    sample(0);
    const char *why = exercise();
    if (why)
        return why;
    if (script && !scenario(app.dwProcessId, main_window, app.hProcess, script, timeout_ms))
        return "scenario_failed";
    if (!ping(timeout_ms))
        return "unresponsive_after_actions";
    if (!owned(main_window) || !PostMessageW(main_window, WM_CLOSE, 0, 0))
        return "close_request";
    if (WaitForSingleObject(app.hProcess, timeout_ms) != WAIT_OBJECT_0)
        return "close_timeout";
    if (!GetExitCodeProcess(app.hProcess, &result))
        return "missing_exit_code";
    return result == expected ? NULL : "unexpected_exit";
}
int
wmain(int argc, WCHAR **argv)
{
    STARTUPINFOW si = {0};
    int i = 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 2 && !wcscmp(argv[1], L"--help"))
    {
        usage();
        return 0;
    }
    if (argc == 3 && !wcscmp(argv[1], L"--job"))
    {
        argc = readjob(argv[2]);
        argv = jobargs;
        if (argc < 2)
        {
            puts("LNTGUI FAIL invalid_job");
            return 2;
        }
    }
    while (i < argc && argv[i][0] == L'-')
    {
        WCHAR *key = argv[i++];
        if (!wcscmp(key, L"--"))
            break;
        if (!wcscmp(key, L"--passive"))
        {
            passive = TRUE;
            continue;
        }
        if (i == argc)
            goto bad;
        WCHAR *val = argv[i++];
        if (!wcscmp(key, L"--script"))
            script = val;
        else if (!wcscmp(key, L"--class"))
            want_class = val;
        else if (!wcscmp(key, L"--cycles"))
        {
            if (!number(val, 1, 10000, &cycles))
                goto bad;
        }
        else if (!wcscmp(key, L"--timeout-ms"))
        {
            if (!number(val, 250, 300000, &timeout_ms))
                goto bad;
        }
        else if (!wcscmp(key, L"--observe-ms"))
        {
            if (!number(val, 0, 60000, &observe_ms))
                goto bad;
        }
        else if (!wcscmp(key, L"--exit-code"))
        {
            if (!number(val, 0, 255, &expected))
                goto bad;
        }
        else
            goto bad;
    }
    if (i >= argc || !argv[i][0] || observe_ms >= timeout_ms)
        goto bad;
    DWORD length;
    if (!_wcsnicmp(argv[i], L"@os\\", 4))
    {
        length = GetWindowsDirectoryW(fullpath, 32768);
        if (!length || length + wcslen(argv[i] + 3) >= 32768)
            goto bad;
        wcscat(fullpath, argv[i] + 3);
    }
    else
    {
        length = GetFullPathNameW(argv[i], 32768, fullpath, NULL);
        if (!length || length >= 32768)
            goto bad;
    }
    if (!make_command(argc - i, argv + i))
        goto bad;
    si.cb = sizeof(si);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    if (!CreateProcessW(fullpath, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &app))
    {
        printf("LNTGUI FAIL launch_error win32=%lu\n", (unsigned long)GetLastError());
        return 1;
    }
    CloseHandle(app.hThread);
    const char *why = probe();
    if (why)
    {
        DWORD code = 0;
        GetExitCodeProcess(app.hProcess, &code);
        printf("LNTGUI FAIL %s exit=0x%08lx\n", why, (unsigned long)code);
        if (alive())
        {
            TerminateProcess(app.hProcess, 1);
            WaitForSingleObject(app.hProcess, 1500);
        }
    }
    else
        puts("LNTGUI PASS");
    CloseHandle(app.hProcess);
    return why ? 1 : 0;
bad:
    usage();
    puts("LNTGUI FAIL bad_arguments");
    return 2;
}
