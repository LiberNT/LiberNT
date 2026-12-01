/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Boundary feedback for panning gestures
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uxthemep.h"

typedef struct _PANNING_STATE
{
    struct _PANNING_STATE *Next;
    HWND Root;
    LONG OffsetX;
    LONG OffsetY;
} PANNING_STATE, *PPANNING_STATE;

static CRITICAL_SECTION PanningLock;
static CRITICAL_SECTION_DEBUG PanningLockDebug =
{
    0, 0, &PanningLock,
    { &PanningLockDebug.ProcessLocksList, &PanningLockDebug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": PanningLock") }
};
static CRITICAL_SECTION PanningLock = { &PanningLockDebug, -1, 0, 0, 0, 0 };
static PPANNING_STATE PanningStates;

static HWND
PanningRoot(HWND hwnd)
{
    HWND root;

    if (!IsWindow(hwnd))
        return hwnd;
    root = GetAncestor(hwnd, GA_ROOT);
    return root ? root : hwnd;
}

static PPANNING_STATE *
FindPanningState(HWND root)
{
    PPANNING_STATE *link;

    for (link = &PanningStates; *link; link = &(*link)->Next)
    {
        if ((*link)->Root == root)
            return link;
    }
    return NULL;
}

BOOL WINAPI
BeginPanningFeedback(HWND hwnd)
{
    PPANNING_STATE state;
    HWND root;

    root = PanningRoot(hwnd);

    EnterCriticalSection(&PanningLock);
    if (!FindPanningState(root))
    {
        state = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*state));
        if (!state)
        {
            LeaveCriticalSection(&PanningLock);
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        state->Root = root;
        state->Next = PanningStates;
        PanningStates = state;
    }
    LeaveCriticalSection(&PanningLock);
    return TRUE;
}

BOOL WINAPI
UpdatePanningFeedback(HWND hwnd, LONG lTotalOverpanOffsetX, LONG lTotalOverpanOffsetY, BOOL fInInertia)
{
    PPANNING_STATE *link;

    UNREFERENCED_PARAMETER(fInInertia);

    EnterCriticalSection(&PanningLock);
    link = FindPanningState(PanningRoot(hwnd));
    if (!link)
    {
        LeaveCriticalSection(&PanningLock);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    (*link)->OffsetX = lTotalOverpanOffsetX;
    (*link)->OffsetY = lTotalOverpanOffsetY;
    LeaveCriticalSection(&PanningLock);
    /* TODO: the overpan offset is not applied as a visual offset by the compositor; the window rectangle never changes, as on Windows 11 */
    return TRUE;
}

BOOL WINAPI
EndPanningFeedback(HWND hwnd, BOOL fAnimateBack)
{
    PPANNING_STATE *link, state;

    UNREFERENCED_PARAMETER(fAnimateBack);

    EnterCriticalSection(&PanningLock);
    link = FindPanningState(PanningRoot(hwnd));
    if (!link)
    {
        LeaveCriticalSection(&PanningLock);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    state = *link;
    *link = state->Next;
    LeaveCriticalSection(&PanningLock);
    HeapFree(GetProcessHeap(), 0, state);
    return TRUE;
}
