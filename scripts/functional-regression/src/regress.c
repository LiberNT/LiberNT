/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run ordered functional regression cases in one desktop session
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

static DWORD last, shell;
static unsigned current;
static WCHAR disc[MAX_PATH], sys[MAX_PATH], windows[MAX_PATH], work[MAX_PATH];
static WCHAR command[32768], arena[32768], *argvs[256];
static char raw[65536], observed[65537], gold[65537];

static void
tick(void)
{
    DWORD now = GetTickCount();
    if (now - last >= 1500)
    {
        printf("LNR BEAT %u %lu\n", current, (unsigned long)now);
        last = now;
    }
}
static HANDLE
stream(const WCHAR *name, BOOL write, BOOL inherit)
{
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, inherit};
    return CreateFileW(
        name, GENERIC_READ | (write ? GENERIC_WRITE : 0), FILE_SHARE_READ | FILE_SHARE_DELETE, &sa,
        write ? CREATE_NEW : OPEN_EXISTING,
        write ? (FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE) : FILE_ATTRIBUTE_NORMAL, NULL);
}
static void
close_handle(HANDLE h)
{
    if (h && h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
}
static BOOL
create_work(void)
{
    WCHAR tmp[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, disc);
    if (!n || n >= MAX_PATH)
        return FALSE;
    if (n > 2 && disc[n - 1] == L'\\')
        disc[n - 1] = 0;
    n = GetSystemDirectoryW(sys, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return FALSE;
    n = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return FALSE;
    n = GetTempPathW(MAX_PATH, tmp);
    if (!n || n > MAX_PATH - 60)
        return FALSE;
    swprintf(
        work, MAX_PATH, L"%lsreg-%08lx-%08lx", tmp, (unsigned long)GetCurrentProcessId(),
        (unsigned long)GetTickCount());
    return CreateDirectoryW(work, NULL);
}
static int
ping_file(void)
{
    const char bytes[] = "REG-PROBE";
    char b[sizeof(bytes)];
    HANDLE f = stream(L"after.tmp", TRUE, FALSE);
    if (f == INVALID_HANDLE_VALUE)
        return 3;
    DWORD n;
    BOOL ok = WriteFile(f, bytes, sizeof(bytes), &n, NULL) && n == sizeof(bytes) && FlushFileBuffers(f) &&
              SetFilePointer(f, 0, NULL, FILE_BEGIN) == 0 && ReadFile(f, b, sizeof(b), &n, NULL) && n == sizeof(b) &&
              !memcmp(b, bytes, n);
    CloseHandle(f);
    return ok ? 73 : 4;
}
static BOOL
health(void)
{
    DWORD start = GetTickCount(), pid = 0;
    const char *why = "SHELL";
    for (;;)
    {
        HWND w = GetShellWindow();
        if (!w)
            w = FindWindowW(L"Shell_TrayWnd", NULL);
        DWORD_PTR reply = 0;
        if (w && GetWindowThreadProcessId(w, &pid) && pid &&
            SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 1200, &reply))
            break;
        if (GetTickCount() - start >= (current ? 7500u : 120000u))
            goto fail;
        tick();
        Sleep(100);
    }
    if (shell && shell != pid)
    {
        why = "RESTART";
        goto fail;
    }
    shell = pid;
    WCHAR path[MAX_PATH], line[] = L"regress.exe --probe";
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    DWORD len = GetModuleFileNameW(NULL, path, MAX_PATH);
    why = "PROCESS";
    if (!len || len >= MAX_PATH || !CreateProcessW(path, line, NULL, NULL, FALSE, 0, NULL, work, &si, &pi))
        goto fail;
    CloseHandle(pi.hThread);
    start = GetTickCount();
    while (WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT)
    {
        tick();
        if (GetTickCount() - start > 8000)
        {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
    }
    DWORD code = 0;
    BOOL ok = GetExitCodeProcess(pi.hProcess, &code) && code == 73;
    CloseHandle(pi.hProcess);
    if (!ok)
    {
        why = "PROBE";
        goto fail;
    }
    printf("LNR HEALTH %u OK %lu\n", current, (unsigned long)pid);
    return TRUE;
fail:
    printf("LNR HEALTH %u %s %lu\n", current, why, (unsigned long)pid);
    return FALSE;
}

static BOOL
path_args(const char *file)
{
    FILE *fp = fopen(file, "rb");
    if (!fp)
        return FALSE;
    size_t n = fread(raw, 1, sizeof(raw), fp);
    BOOL ok = n && n < sizeof(raw) && !ferror(fp) && !memchr(raw, 0, n);
    fclose(fp);
    if (!ok)
        return FALSE;
    raw[n] = 0;
    size_t used = 0;
    unsigned count = 0;
    for (char *p = raw; *p;)
    {
        char *e = strchr(p, '\n');
        if (!e || count >= 256)
            return FALSE;
        *e = 0;
        const WCHAR *prefix = L"";
        if (!strncmp(p, "@disc\\", 6))
        {
            prefix = disc;
            p += 5;
        }
        else if (!strncmp(p, "@sys\\", 5))
        {
            prefix = sys;
            p += 4;
        }
        else if (!strncmp(p, "@win\\", 5))
        {
            prefix = windows;
            p += 4;
        }
        else if (!strncmp(p, "@work\\", 6))
        {
            prefix = work;
            p += 5;
        }
        else if (!count)
            return FALSE;
        size_t length = wcslen(prefix);
        if (used + length + 1 >= 32768)
            return FALSE;
        argvs[count++] = arena + used;
        memcpy(arena + used, prefix, length * sizeof(WCHAR));
        used += length;
        int got = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, arena + used, (int)(32768 - used));
        if (got <= 0)
            return FALSE;
        used += got;
        p = e + 1;
    }
    WCHAR *out = command;
#define EMIT(c)                                                                                                        \
    do                                                                                                                 \
    {                                                                                                                  \
        if (out >= command + 32767)                                                                                    \
            return FALSE;                                                                                              \
        *out++ = (c);                                                                                                  \
    } while (0)
    for (unsigned i = 0; i < count; i++)
    {
        const WCHAR *s = argvs[i];
        if (i)
            EMIT(L' ');
        if (*s && !wcspbrk(s, L" \t\""))
        {
            while (*s)
                EMIT(*s++);
            continue;
        }
        EMIT(L'"');
        for (;;)
        {
            unsigned nslash = 0;
            while (*s == L'\\')
            {
                s++;
                nslash++;
            }
            if (*s == 0 || *s == L'"')
                nslash *= 2;
            for (unsigned j = 0; j < nslash; j++)
                EMIT(L'\\');
            if (!*s)
                break;
            if (*s == L'"')
                EMIT(L'\\');
            EMIT(*s++);
        }
        EMIT(L'"');
    }
#undef EMIT
    *out = 0;
    return count > 0;
}

static BOOL
read_small(HANDLE h, char *buf, DWORD *len)
{
    if (SetFilePointer(h, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER || !ReadFile(h, buf, 65537, len, NULL) ||
        *len > 65536)
        return FALSE;
    buf[*len] = 0;
    return TRUE;
}
static void
show_hex(const char *label, const char *buf, DWORD size, DWORD at)
{
    printf("diff %s length=%lu offset=%lu bytes=", label, (unsigned long)size, (unsigned long)at);
    for (DWORD i = at; i < size && i < at + 48; i++)
        printf("%02x", (unsigned char)buf[i]);
    puts("");
}
static BOOL
matches(HANDLE actual, HANDLE expected, char mode)
{
    DWORD a, b;
    if (!read_small(actual, observed, &a) || !read_small(expected, gold, &b))
        return FALSE;
    char *value = observed;
    if (mode == 'L')
    {
        while (a && (value[a - 1] == '\r' || value[a - 1] == '\n'))
            a--;
        DWORD i = a;
        while (i && value[i - 1] != '\n')
            i--;
        value += i;
        a -= i;
    }
    DWORD diff = 0;
    while (diff < a && diff < b && value[diff] == gold[diff])
        ++diff;
    if (diff == a && diff == b)
        return TRUE;
    show_hex("expected", gold, b, diff);
    show_hex("actual", value, a, diff);
    return FALSE;
}
static BOOL
empty_job(HANDLE job)
{
    DWORD begin = GetTickCount();
    for (;;)
    {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info;
        if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof(info), NULL))
            return FALSE;
        if (!info.ActiveProcesses)
            return TRUE;
        if (GetTickCount() - begin > 3000)
            return FALSE;
        tick();
        Sleep(40);
    }
}

static BOOL
step(unsigned ordinal, unsigned index, unsigned timeout, unsigned wanted, char mode, BOOL *drained)
{
    WCHAR path[MAX_PATH];
    char jobfile[32];
    HANDLE input = NULL, output = NULL, error = NULL, expected = NULL, job = NULL;
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit = {0};
    DWORD rc = ~0u, begin = GetTickCount(), oserr = 0;
    const char *outcome = "SETUP";
    printf("LNR BEGIN %u %u\n", current, index);
    snprintf(jobfile, sizeof(jobfile), "a%04u.cmdline", ordinal);
    if (!path_args(jobfile))
        goto end;
    swprintf(path, MAX_PATH, L"a%04u.in", ordinal);
    input = stream(path, FALSE, TRUE);
    swprintf(path, MAX_PATH, L"a%04u.ref", ordinal);
    expected = stream(path, FALSE, FALSE);
    swprintf(path, MAX_PATH, L"%ls\\o%04u.tmp", work, ordinal);
    output = stream(path, TRUE, TRUE);
    swprintf(path, MAX_PATH, L"%ls\\e%04u.tmp", work, ordinal);
    error = stream(path, TRUE, TRUE);
    if (input == INVALID_HANDLE_VALUE || output == INVALID_HANDLE_VALUE || error == INVALID_HANDLE_VALUE ||
        expected == INVALID_HANDLE_VALUE)
        goto end;
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    job = CreateJobObjectW(NULL, NULL);
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit)))
        goto end;
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input;
    si.hStdOutput = output;
    si.hStdError = error;
    outcome = "LAUNCH";
    if (!CreateProcessW(argvs[0], command, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, work, &si, &pi))
        goto end;
    outcome = "JOB";
    if (!AssignProcessToJobObject(job, pi.hProcess) || ResumeThread(pi.hThread) == (DWORD)-1)
    {
        oserr = GetLastError();
        TerminateProcess(pi.hProcess, 1);
        goto end;
    }
    for (;;)
    {
        DWORD state = WaitForSingleObject(pi.hProcess, 100);
        if (state == WAIT_OBJECT_0)
            break;
        tick();
        if (state != WAIT_TIMEOUT || GetTickCount() - begin >= timeout * 1000u)
        {
            outcome = "TIMEOUT";
            goto end;
        }
    }
    if (!GetExitCodeProcess(pi.hProcess, &rc))
        goto end;
    if (!empty_job(job))
    {
        outcome = "LEFTOVERS";
        goto end;
    }
    if (rc != wanted)
        outcome = "EXIT";
    else if (!matches(output, expected, mode))
        outcome = "MISMATCH";
    else
        outcome = "OK";
end:
    if (!oserr && rc == ~0u)
        oserr = GetLastError();
    if (job && pi.hProcess)
    {
        if (strcmp(outcome, "OK"))
            TerminateJobObject(job, 1);
        if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0 || !empty_job(job))
            *drained = FALSE;
    }
    if (strcmp(outcome, "OK"))
    {
        DWORD n;
        printf("diagnostic win32=%lu\n", (unsigned long)oserr);
        if (error && error != INVALID_HANDLE_VALUE && read_small(error, observed, &n) && n)
            show_hex("stderr", observed, n, 0);
        if (output && output != INVALID_HANDLE_VALUE && read_small(output, observed, &n) && n)
            show_hex("stdout", observed, n, n > 48 ? n - 48 : 0);
    }
    close_handle(pi.hThread);
    close_handle(pi.hProcess);
    close_handle(job);
    close_handle(input);
    close_handle(output);
    close_handle(error);
    close_handle(expected);
    printf(
        "LNR STEP %u %u %s %lu %lu\n", current, index, outcome, (unsigned long)rc,
        (unsigned long)(GetTickCount() - begin));
    return !strcmp(outcome, "OK");
}

int
wmain(int argc, WCHAR **argv)
{
    if (argc == 2 && !wcscmp(argv[1], L"--probe"))
        return ping_file();
    setvbuf(stdout, NULL, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    FILE *plan = fopen("plan.txt", "r");
    char signature[65], name[64], mode;
    unsigned count, steps, timeout, wanted, ordinal = 0;
    if (!plan || fscanf(plan, "%64s %u", signature, &count) != 2 || !count || count > 256 || !create_work())
        return 2;
    printf("LNR START %s %u\n", signature, count);
    last = GetTickCount();
    BOOL all = health(), proceed = all;
    unsigned finished = 0;
    for (current = 1; proceed && current <= count; current++)
    {
        if (fscanf(plan, "%63s %u", name, &steps) != 2 || !steps || steps > 64)
            return 2;
        printf("LNR CASE %u %s\n", current, name);
        BOOL clean = TRUE, ok = TRUE;
        for (unsigned j = 1; j <= steps; j++, ordinal++)
        {
            if (fscanf(plan, "%u %u %c", &timeout, &wanted, &mode) != 3 || !timeout || timeout > 3600 ||
                (mode != 'L' && mode != 'E'))
                return 2;
            if (ok)
                ok = step(ordinal, j, timeout, wanted, mode, &clean);
        }
        if (!ok)
            all = FALSE;
        if (!clean)
        {
            printf("LNR HEALTH %u CLEANUP %lu\n", current, (unsigned long)shell);
            all = FALSE;
            break;
        }
        if (!health())
        {
            all = FALSE;
            break;
        }
        finished++;
    }
    fclose(plan);
    for (unsigned i = 0; i < 2; i++)
    {
        WCHAR path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%ls\\%ls", work, i ? L"lua.exe" : L"sample.exe");
        DeleteFileW(path);
    }
    if (!RemoveDirectoryW(work))
        puts("diagnostic nonempty test directory");
    printf("LNR DONE %s %u\n", all ? "OK" : "FAIL", finished);
    return all ? 0 : 1;
}
