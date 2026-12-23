#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <string.h>

#define LIMIT 64
#define MAX_TITLE 512

typedef struct {
    HWND hwnd;
    DWORD pid, tid;
    RECT rect;
    WCHAR cls[32], title[MAX_TITLE], image[MAX_PATH];
} RECORD;
typedef struct { unsigned count; BOOL overflow; RECORD rows[LIMIT]; } CENSUS;
static BOOL CALLBACK Collect(HWND hwnd, LPARAM arg)
{
    CENSUS *c = (CENSUS *)arg;
    WCHAR cls[32];
    DWORD n;
    HANDLE proc;
    RECORD *r;
    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, cls, _countof(cls)) ||
        (lstrcmpW(cls, L"CabinetWClass") && lstrcmpW(cls, L"ExploreWClass"))) return TRUE;
    if (c->count == LIMIT) { c->overflow = TRUE; return FALSE; }
    r = &c->rows[c->count++];
    r->hwnd = hwnd;
    r->tid = GetWindowThreadProcessId(hwnd, &r->pid);
    lstrcpyW(r->cls, cls);
    if (!GetWindowRect(hwnd, &r->rect)) c->overflow = TRUE;
    if (!GetWindowTextW(hwnd, r->title, _countof(r->title)) && GetWindowTextLengthW(hwnd)) c->overflow = TRUE;
    if (GetWindowTextLengthW(hwnd) >= MAX_TITLE - 1) c->overflow = TRUE;
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, r->pid);
    if (proc) {
        n = _countof(r->image);
        if (!QueryFullProcessImageNameW(proc, 0, r->image, &n)) r->image[0] = 0;
        CloseHandle(proc);
    }
    return TRUE;
}
static BOOL Snapshot(CENSUS *c)
{
    ZeroMemory(c, sizeof(*c));
    return EnumWindows(Collect, (LPARAM)c) && !c->overflow;
}
static BOOL HasInputDesktop(void)
{
    HDESK input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    HDESK thread = GetThreadDesktop(GetCurrentThreadId());
    WCHAR a[256], b[256];
    BOOL same = input && thread && GetUserObjectInformationW(input, UOI_NAME, a, sizeof(a), NULL) &&
        GetUserObjectInformationW(thread, UOI_NAME, b, sizeof(b), NULL) && !lstrcmpiW(a, b);
    if (input) CloseDesktop(input);
    return same;
}
static const RECORD *FindWindowRecord(const CENSUS *c, HWND hwnd)
{
    unsigned i;

    for (i = 0; i < c->count; ++i)
    {
        if (c->rows[i].hwnd == hwnd)
            return &c->rows[i];
    }
    return NULL;
}

static BOOL WaitForF8(void)
{
    DWORD start = GetTickCount();
    BOOL released = FALSE;
    while (GetTickCount() - start < 90000)
    {
        if (!(GetAsyncKeyState(VK_F8) & 0x8000)) released = TRUE;
        else if (released) return TRUE;
        Sleep(50);
    }
    return FALSE;
}
static BOOL Sample(CENSUS *first, CENSUS *second, HWND *fg)
{
    HWND a = GetForegroundWindow();
    if (!Snapshot(first)) return FALSE;
    Sleep(1000);
    *fg = GetForegroundWindow();
    if (!Snapshot(second)) return FALSE;
    return a == *fg && first->count == second->count &&
        !memcmp(first->rows, second->rows, first->count * sizeof(first->rows[0]));
}
static void Dump(const char *stage, CENSUS *c, HWND fg)
{
    unsigned i;
    trace("%s foreground=%p count=%u\n", stage, fg, c->count);
    for (i = 0; i < c->count; ++i) {
        RECORD *r = &c->rows[i];
        trace("%s row=%u hwnd=%p pid=%lu tid=%lu rect=(%ld,%ld,%ld,%ld)\n", stage, i, r->hwnd, r->pid, r->tid,
              r->rect.left, r->rect.top, r->rect.right, r->rect.bottom);
        trace("%s row=%u class=%s\n", stage, i, wine_dbgstr_w(r->cls));
        trace("%s row=%u title=%s\n", stage, i, wine_dbgstr_w(r->title));
        trace("%s row=%u image=%s\n", stage, i, wine_dbgstr_w(r->image));
    }
}
START_TEST(FolderReuseObserver)
{
    CENSUS *a, *b;
    RECORD first;
    const RECORD *existing;
    WCHAR path[MAX_PATH];
    UINT length;
    HWND fg = NULL;
    if (!winetest_interactive) { skip("set WINETEST_INTERACTIVE=1\n"); return; }
    if (!HasInputDesktop()) { skip("input desktop unavailable\n"); return; }
    length = GetWindowsDirectoryW(path, _countof(path));
    if (!length || length >= _countof(path))
    {
        skip("system Windows directory unavailable\n");
        return;
    }
    a = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*a));
    b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*b));
    if (!a || !b) { skip("allocation failed\n"); goto done; }
    if (!Sample(a, b, &fg) || b->count) {
        skip("baseline requires a stable desktop with no visible Cabinet/Explore windows\n"); goto done;
    }
    Dump("baseline", b, fg);
    trace("Open %s via Start > Run; visually confirm the folder and press F8 while it is foreground (90 seconds).\n",
          wine_dbgstr_w(path));
    if (!WaitForF8() || !Sample(a, b, &fg) || b->count != 1 || !FindWindowRecord(b, fg)) {
        skip("first open not confirmed as one stable foreground Explorer window\n"); goto done;
    }
    first = b->rows[0];
    Dump("first", b, fg);
    trace("Repeat Start > Run of %s; visually confirm the folder and press F8 while it is foreground (90 seconds).\n",
          wine_dbgstr_w(path));
    if (!WaitForF8() || !Sample(a, b, &fg) || !b->count || !FindWindowRecord(b, fg)) {
        skip("second open not confirmed as stable foreground Explorer window\n"); goto done;
    }
    Dump("second", b, fg);
    existing = FindWindowRecord(b, first.hwnd);
    ok(b->count == 1, "second open left %u visible Explorer windows, expected one\n", b->count);
    ok(fg == first.hwnd, "second open foreground %p differs from first window %p\n", fg, first.hwnd);
    ok(existing && existing->pid == first.pid && existing->tid == first.tid,
       "first Explorer window %p no longer has pid %lu and tid %lu\n", first.hwnd, first.pid, first.tid);
done:
    if (a) HeapFree(GetProcessHeap(), 0, a);
    if (b) HeapFree(GetProcessHeap(), 0, b);
}
