/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check drag shadow state against applied window positions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>

typedef int BOOL;
typedef void *HRGN;
typedef struct { int left, top, right, bottom; } RECT;
typedef struct { RECT rcWindow; int spwndParent; HRGN hrgnClip; } WND, *PWND;
typedef struct { BOOL RemoteDragActive; } REDIRECT_ENTRY;

enum { FALSE, TRUE, HTCAPTION, SC_MOVE, SC_SIZE, WM_MOUSEMOVE, WM_KEYDOWN, WM_LBUTTONUP, VK_RETURN, VK_ESCAPE };
enum PositionResult { Applied, Rejected, Constrained, RejectFirst, ConstrainFirst };

static REDIRECT_ENTRY Entry;
static unsigned int DamageCount;
static enum PositionResult Result;
static int gulRemoteSessionId, Redirected;

#define _In_
#define VOID void
#define ASSERT assert
#define MK_LBUTTON 1
#define UserIsEnteredExclusive() TRUE
#define IntCompositionFind(w) ((w) ? &Entry : NULL)
#define IntCompositionDamageWindowMetadata(w) (++DamageCount)
#define UserGetDesktopWindow() 1
#define IntCompositionGetRedirectSurface(w) (Redirected ? &Entry : NULL)
#define PsGetCurrentProcessSessionId() 1
#define MsqGetDownKeyState(q) MK_LBUTTON
#define GreCreateRectRgnIndirect(r) (r)
#define GreDeleteObject(h) ((void)0)
#define NtGdiCombineRgn(...) ((void)0)
#define UpdateThreadWindows(...) ((void)0)
#define co_WinPosSetWindowPos(w, after, x, y, ...) Position(w, x, y)

#include "drag_setter.h"

static BOOL Position(PWND wnd, int x, int y)
{
    enum PositionResult result = Result;

    if (result == RejectFirst || result == ConstrainFirst)
        Result = Applied;
    if (result == Applied)
    {
        wnd->rcWindow.left = x;
        wnd->rcWindow.top = y;
    }
    return result != Rejected && result != RejectFirst;
}

struct drag_case
{
    const char *name;
    enum PositionResult result;
    BOOL remote, mouse, redirected;
    int command, dx, dy, end;
    BOOL first, second;
};

static int RunDrag(const struct drag_case *test)
{
    WND window = { { 0, 0, 100, 100 }, 1, NULL };
    PWND pwnd = &window;
    int syscommand = test->command, hittest = syscommand == SC_MOVE ? HTCAPTION : 0;
    BOOL bMouseDrag = test->mouse, g_bWindowSnapEnabled = FALSE;
    BOOL RemoteDragActive = FALSE, ImeUiUpdatePending = FALSE;
    struct { int message, wParam; } msg;
    unsigned int step;
    BOOL observed[2] = { FALSE, FALSE };

    Result = test->result;
    gulRemoteSessionId = test->remote;
    Redirected = test->redirected;
    Entry.RemoteDragActive = FALSE;
    DamageCount = 0;

    for (step = 0; step < 3; ++step)
    {
        int x = (step + 1) * test->dx, y = (step + 1) * test->dy;
        RECT newRect = { x, y, x + 100, y + 100 };

        msg.message = step < 2 ? WM_MOUSEMOVE : (test->end == VK_ESCAPE ? WM_KEYDOWN : WM_LBUTTONUP);
        msg.wParam = test->end;
#include "drag_exit.h"
        if (step == 2)
            return 1;
#include "drag_position.h"
        observed[step] = Entry.RemoteDragActive;
    }
#include "drag_cleanup.h"
    (void)ImeUiUpdatePending;
    if (observed[0] != test->first || observed[1] != test->second ||
        Entry.RemoteDragActive || DamageCount != (test->second ? 2u : 0u))
    {
        fprintf(stderr, "%s: dragging %d, %d, final %d, metadata updates %u\n", test->name,
                observed[0], observed[1], Entry.RemoteDragActive, DamageCount);
        return 1;
    }
    return 0;
}

int main(void)
{
    static const struct drag_case cases[] =
    {
        { "release", Applied, 1, 1, 1, SC_MOVE, 8, 0, WM_LBUTTONUP, 1, 1 },
        { "escape", Applied, 1, 1, 1, SC_MOVE, 0, 8, VK_ESCAPE, 1, 1 },
        { "stationary", Applied, 1, 1, 1, SC_MOVE, 0, 0, WM_LBUTTONUP, 0, 0 },
        { "console", Applied, 0, 1, 1, SC_MOVE, 8, 0, WM_LBUTTONUP, 0, 0 },
        { "keyboard", Applied, 1, 0, 1, SC_MOVE, 8, 0, VK_ESCAPE, 0, 0 },
        { "resize", Applied, 1, 1, 1, SC_SIZE, 8, 0, WM_LBUTTONUP, 0, 0 },
        { "unredirected", Applied, 1, 1, 0, SC_MOVE, 8, 0, WM_LBUTTONUP, 0, 0 },
        { "failed", Rejected, 1, 1, 1, SC_MOVE, 8, 0, WM_LBUTTONUP, 0, 0 },
        { "unchanged", Constrained, 1, 1, 1, SC_MOVE, 8, 0, VK_ESCAPE, 0, 0 },
        { "retry failure", RejectFirst, 1, 1, 1, SC_MOVE, 8, 0, VK_ESCAPE, 0, 1 },
        { "retry unchanged", ConstrainFirst, 1, 1, 1, SC_MOVE, 8, 0, WM_LBUTTONUP, 0, 1 }
    };
    unsigned int i, failures = 0;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        failures += RunDrag(&cases[i]);
    return failures != 0;
}
