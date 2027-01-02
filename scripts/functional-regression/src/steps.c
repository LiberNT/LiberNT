/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Execute declarative Win32 GUI scenario steps
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#ifndef UNICODE
#define UNICODE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#define SCRIPT_MAX 65536
#define COMMAND_MAX 256
#define TEXT_MAX 4096

enum Op
{
    TREE,
    WAIT_FOR,
    ENABLED,
    GONE,
    SET_TEXT,
    EXPECT_TEXT,
    CLICK,
    MENU
};
struct Step
{
    enum Op op;
    unsigned line, id, index, command;
    wchar_t *rootclass, *childclass, *value;
};
struct Search
{
    DWORD pid;
    HANDLE process;
    struct Step *step;
    HWND found;
    unsigned count;
    int child;
};

static int
running(DWORD pid, HANDLE process, HWND h)
{
    DWORD owner = 0;
    return h && WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetWindowThreadProcessId(h, &owner) && owner == pid;
}

static BOOL CALLBACK
visit(HWND h, LPARAM data)
{
    struct Search *s = (struct Search *)data;
    struct Step *a = s->step;
    wchar_t name[256];
    if (!IsWindowVisible(h) || !running(s->pid, s->process, h) || !GetClassNameW(h, name, 256))
        return TRUE;
    if (a->op == TREE)
    {
        char safe[256];
        unsigned i;
        for (i = 0; name[i]; ++i)
            safe[i] = name[i] >= 32 && name[i] <= 126 ? (char)name[i] : '?';
        safe[i] = 0;
        printf(
            "STEP %s class=%s id=%d enabled=%d\n", s->child ? " child" : "window", safe, s->child ? GetDlgCtrlID(h) : 0,
            !!IsWindowEnabled(h));
        ++s->count;
        if (!s->child && s->count < 256)
        {
            s->child = 1;
            EnumChildWindows(h, visit, data);
            s->child = 0;
        }
        return s->count < 256;
    }
    if (!s->child)
    {
        if (lstrcmpiW(a->rootclass, name))
            return TRUE;
    }
    else if (a->id)
    {
        if ((unsigned)GetDlgCtrlID(h) != a->id)
            return TRUE;
    }
    else if (lstrcmpiW(a->childclass, name))
        return TRUE;
    ++s->count;
    if (!s->child || !a->index || a->index == s->count)
        s->found = h;
    if (s->child && a->index)
        return a->index != s->count;
    return s->count < 2;
}

static HWND
locate(DWORD pid, HWND main_window, HANDLE process, struct Step *a, int *ambiguous)
{
    struct Search s = {pid, process, a, NULL, 0, 0};
    HWND root = main_window;
    *ambiguous = 0;
    if (a->rootclass || a->op == TREE)
    {
        EnumWindows(visit, (LPARAM)&s);
        if (a->op == TREE)
            return s.count ? main_window : NULL;
        if (s.count > 1)
        {
            *ambiguous = 1;
            return NULL;
        }
        root = s.found;
    }
    if (!running(pid, process, root) || !IsWindowVisible(root))
        return NULL;
    if (!a->childclass && !a->id)
        return root;
    s.found = NULL;
    s.child = 1;
    s.count = 0;
    EnumChildWindows(root, visit, (LPARAM)&s);
    if (s.count > 1 && !a->index)
    {
        *ambiguous = 1;
        return NULL;
    }
    return s.found;
}

static wchar_t *
word(wchar_t **p)
{
    wchar_t *start = *p + wcsspn(*p, L" \t");
    *p = start + wcscspn(start, L" \t");
    if (**p)
        *(*p)++ = 0;
    *p += wcsspn(*p, L" \t");
    return start;
}

static int
number(wchar_t *s, unsigned *out, unsigned max)
{
    wchar_t *end;
    if (*s < L'0' || *s > L'9')
        return 0;
    unsigned long n = wcstoul(s, &end, s[0] == L'0' && (s[1] == L'x' || s[1] == L'X') ? 16 : 10);
    if (*end || !n || n > max)
        return 0;
    *out = (unsigned)n;
    return 1;
}

static int
selector(wchar_t *s, struct Step *a)
{
    wchar_t *suffix = wcschr(s, L'/');
    if (suffix)
        *suffix++ = 0;
    if (!wcscmp(s, L"dialog"))
        a->rootclass = L"#32770";
    else if (!wcsncmp(s, L"window:", 7) && s[7])
        a->rootclass = s + 7;
    else if (wcscmp(s, L"main"))
    {
        if (suffix)
            return 0;
        suffix = s;
    }
    if (!suffix)
        return 1;
    if (!*suffix || wcschr(suffix, L'/'))
        return 0;
    if (*suffix == L'#')
        return number(suffix + 1, &a->id, 0x7fffffff);
    wchar_t *index = wcschr(suffix, L'[');
    if (index)
    {
        *index++ = 0;
        wchar_t *end = wcschr(index, L']');
        if (!end || end[1])
            return 0;
        *end = 0;
        if (!number(index, &a->index, 65535))
            return 0;
    }
    a->childclass = suffix;
    return *suffix && !wcschr(suffix, L']');
}

static int
parse(wchar_t *line, struct Step *a)
{
    const wchar_t *names[] = {L"tree", L"wait", L"enabled", L"gone", L"set", L"text", L"click", L"menu"};
    wchar_t *op = word(&line);
    int i;
    for (i = 0; i <= MENU && wcscmp(op, names[i]); ++i)
    {
    }
    if (i > MENU)
        return 0;
    a->op = (enum Op)i;
    if (i == TREE)
        return !*line;
    wchar_t *arg = word(&line);
    if (i == MENU)
        return !*line && number(arg, &a->command, 65535);
    if (!selector(arg, a))
        return 0;
    if (i != SET_TEXT && i != EXPECT_TEXT)
        return !*line;
    if (*line++ != L'"')
        return 0;
    wchar_t *dst = a->value = line;
    while (*line && *line != L'"')
    {
        wchar_t c = *line++;
        if (c == L'\\')
        {
            switch (c = *line++)
            {
                case L'r':
                    c = L'\r';
                    break;
                case L'n':
                    c = L'\n';
                    break;
                case L't':
                    c = L'\t';
                    break;
                case L'\\':
                case L'"':
                    break;
                default:
                    return 0;
            }
        }
        if (dst - a->value >= TEXT_MAX)
            return 0;
        *dst++ = c;
    }
    if (*line != L'"' || line[1 + wcsspn(line + 1, L" \t")])
        return 0;
    *dst = 0;
    return 1;
}

static const char *
execute(DWORD pid, HWND main_window, HANDLE process, struct Step *a, DWORD limit)
{
    DWORD start = GetTickCount();
    for (;;)
    {
        int ambiguous;
        if (WaitForSingleObject(process, 0) != WAIT_TIMEOUT)
            return "process exited";
        HWND h = locate(pid, main_window, process, a, &ambiguous);
        DWORD elapsed = GetTickCount() - start;
        if (elapsed >= limit)
            return "deadline expired";
        if (ambiguous)
            return "ambiguous selector";
        if (a->op == TREE)
            return h ? NULL : "no visible windows";
        if (!h && a->op == GONE && running(pid, process, main_window))
            return NULL;
        if (h && running(pid, process, h))
        {
            if (a->op == WAIT_FOR)
                return NULL;
            if (a->op == EXPECT_TEXT || a->op == SET_TEXT)
            {
                wchar_t text[TEXT_MAX + 2] = {0};
                int set = a->op == SET_TEXT;
                DWORD_PTR result = 0;
                if (!SendMessageTimeoutW(
                        h, set ? WM_SETTEXT : WM_GETTEXT, set ? 0 : TEXT_MAX + 2, (LPARAM)(set ? a->value : text),
                        SMTO_ABORTIFHUNG | SMTO_BLOCK, limit - elapsed, &result))
                    return "text operation failed or timed out";
                if (set)
                    return result == TRUE ? NULL : "control rejected text";
                if (result == wcslen(a->value) && !wcscmp(text, a->value))
                    return NULL;
            }
            else if (IsWindowEnabled(h) && IsWindowEnabled(GetAncestor(h, GA_ROOT)))
            {
                if (a->op == ENABLED)
                    return NULL;
                if (a->op == MENU)
                    return PostMessageW(h, WM_COMMAND, MAKEWPARAM(a->command, 0), 0) ? NULL : "command failed";
                if (a->op == CLICK)
                {
                    wchar_t cls[32];
                    if (!GetClassNameW(h, cls, 32) || lstrcmpiW(cls, L"Button"))
                        return "expected Button";
                    return PostMessageW(h, BM_CLICK, 0, 0) ? NULL : "click failed";
                }
            }
        }
        elapsed = GetTickCount() - start;
        if (elapsed >= limit)
            return "deadline expired";
        DWORD remaining = limit - elapsed;
        if (WaitForSingleObject(process, remaining < 25 ? remaining : 25) != WAIT_TIMEOUT)
            return "process exited";
    }
}

int
scenario(DWORD pid, HWND main_window, HANDLE process, const wchar_t *path, DWORD timeout_ms)
{
    FILE *file = _wfopen(path, L"rb");
    char *raw = malloc(SCRIPT_MAX + 1);
    wchar_t *lines = calloc(SCRIPT_MAX + 1, sizeof(*lines));
    struct Step *steps = calloc(COMMAND_MAX, sizeof(*steps));
    unsigned n = 0, lineno = 0;
    int ok = 0;
    if (!file || !raw || !lines || !steps)
        goto done;
    size_t size = fread(raw, 1, SCRIPT_MAX + 1, file);
    if (!size || size > SCRIPT_MAX || ferror(file) || memchr(raw, 0, size))
        goto done;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw, (int)size, lines, SCRIPT_MAX))
        goto done;
    wchar_t *p = lines + (lines[0] == 0xfeff);
    while (*p)
    {
        ++lineno;
        wchar_t *s = p;
        p += wcscspn(s, L"\r\n");
        if (*p)
        {
            int cr = *p == L'\r';
            *p++ = 0;
            if (cr && *p == L'\n')
                ++p;
        }
        s += wcsspn(s, L" \t");
        if (!*s || *s == L';')
            continue;
        if (n >= COMMAND_MAX || !parse(s, &steps[n]))
            goto done;
        steps[n++].line = lineno;
    }
    if (!n || steps[n - 1].op == CLICK || steps[n - 1].op == MENU)
        goto done;
    for (unsigned i = 0; i < n; ++i)
    {
        printf("STEP line=%u start\n", steps[i].line);
        fflush(stdout);
        const char *err = execute(pid, main_window, process, &steps[i], timeout_ms);
        if (err)
        {
            printf("STEP line=%u error=%s\n", steps[i].line, err);
            goto cleanup;
        }
    }
    printf("STEP complete count=%u\n", n);
    ok = 1;
    goto cleanup;
done:
    printf("STEP invalid scenario or unreadable file near line=%u\n", lineno);
cleanup:
    if (file)
        fclose(file);
    free(raw);
    free(lines);
    free(steps);
    fflush(stdout);
    return ok;
}
