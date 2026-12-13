#include "cabinet.h"
#include "reuse.h"

struct ReuseRequest
{
    ReuseRequest *next;
    LONG refs;
    ULONG_PTR token;
    HWND hwnd;
    PIDLIST_ABSOLUTE pidl;
    BOOL committed;
};

static SRWLOCK g_lock = SRWLOCK_INIT;
static ReuseRequest *g_requests;
static ULONG_PTR g_nextToken;

static void ReleaseRequest(ReuseRequest *request)
{
    if (!InterlockedDecrement(&request->refs))
    {
        ILFree(request->pidl);
        delete request;
    }
}

void Cabinet_DispatchReuse(CCabinetWindow *window, HWND hwnd, ULONG_PTR token)
{
    ReuseRequest *request, *cursor;
    BOOL match, committed = FALSE;

    AcquireSRWLockExclusive(&g_lock);
    for (request = g_requests; request; request = request->next)
        if (request->token == token && request->hwnd == hwnd)
            break;
    if (request)
        InterlockedIncrement(&request->refs);
    ReleaseSRWLockExclusive(&g_lock);
    if (!request)
        return;

    match = window->IsReuseTarget(request->pidl);
    if (match && window->IsReuseState(request->pidl))
    {
        AcquireSRWLockExclusive(&g_lock);
        for (cursor = g_requests; cursor && cursor != request; cursor = cursor->next) {}
        if (cursor && !request->committed)
            committed = request->committed = TRUE;
        ReleaseSRWLockExclusive(&g_lock);
    }
    if (committed)
        window->ActivateReuse();
    ReleaseRequest(request);
}

struct ReuseSearch
{
    PCIDLIST_ABSOLUTE pidl;
    DWORD start;
    unsigned count;
    BOOL committed;
};

static BOOL CALLBACK FindCandidate(HWND hwnd, LPARAM data)
{
    ReuseSearch *search = reinterpret_cast<ReuseSearch *>(data);
    WCHAR name[32];
    DWORD pid = 0, tid;
    DWORD_PTR result;
    ReuseRequest *request, **link;
    BOOL committed;
    ULONG_PTR token;

    if (GetTickCount() - search->start >= 2000 || search->count >= 32)
        return FALSE;
    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, name, _countof(name)) ||
        lstrcmpW(name, CABINET_CLASS))
        return TRUE;
    tid = GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId() || !tid || tid == GetCurrentThreadId())
        return TRUE;
    ++search->count;
    request = new ReuseRequest();
    if (!request)
        return FALSE;
    ZeroMemory(request, sizeof(*request));
    request->refs = 1;
    request->hwnd = hwnd;
    request->pidl = ILClone(search->pidl);
    if (!request->pidl)
    {
        delete request;
        return FALSE;
    }

    AcquireSRWLockExclusive(&g_lock);
    do
    {
        token = ++g_nextToken;
        if (!token)
            token = ++g_nextToken;
        for (link = &g_requests; *link && (*link)->token != token; link = &(*link)->next) {}
    } while (*link);
    request->token = token;
    request->next = g_requests;
    g_requests = request;
    ReleaseSRWLockExclusive(&g_lock);

    SendMessageTimeoutW(hwnd, WM_CABINET_REUSE, (WPARAM)token, 0,
                        SMTO_ABORTIFHUNG | SMTO_BLOCK, 250, &result);

    AcquireSRWLockExclusive(&g_lock);
    for (link = &g_requests; *link && *link != request; link = &(*link)->next) {}
    if (*link)
        *link = request->next;
    committed = request->committed;
    ReleaseSRWLockExclusive(&g_lock);
    ReleaseRequest(request);
    if (committed)
    {
        search->committed = TRUE;
        return FALSE;
    }
    return TRUE;
}

BOOL Cabinet_TryReuse(PCIDLIST_ABSOLUTE pidl)
{
    ReuseSearch search = { pidl, GetTickCount(), 0, FALSE };
    EnumWindows(FindCandidate, reinterpret_cast<LPARAM>(&search));
    return search.committed;
}
