/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tray window reads the WM_NCCALCSIZE rectangle from lParam
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#include <errno.h>
#include <string.h>

static void RunNcCalcSizeChild(BOOL UseParams)
{
    CComObject<CTrayWindow> TrayObject;
    CTrayWindow *Tray = &TrayObject;
    BOOL Handled = TRUE;

    Tray->m_Theme = (HTHEME)1;
    Tray->m_Position = ABE_BOTTOM;
    g_TaskbarSettings.Locked = FALSE;

    if (!UseParams)
    {
        RECT Rect = { 0, 0, 100, 100 };
        Tray->OnNcCalcSize(0, FALSE, (LPARAM)&Rect, Handled);
        _exit(Rect.top == 7 && Rect.bottom == 100 ? 0 : 2);
    }

    WINDOWPOS WindowPos = {};
    NCCALCSIZE_PARAMS Params = {};
    Params.lppos = &WindowPos;
    Params.rgrc[0] = { 0, 0, 100, 100 };
    Tray->OnNcCalcSize(0, TRUE, (LPARAM)&Params, Handled);
    _exit(Params.rgrc[0].top == 7 && Params.rgrc[0].bottom == 100 ? 0 : 2);
}

static void TestNcCalcSize(BOOL UseParams, const char *Name)
{
    pid_t Pid = fork();
    int Status = 0;

    if (Pid == 0)
        RunNcCalcSizeChild(UseParams);
    BOOL Started = Pid > 0;
    BOOL Waited = Started && waitpid(Pid, &Status, 0) == Pid;
    CHECK(Waited);
    if (!Waited)
    {
        fprintf(stderr, "%s: child %s: %s\n", Name, Started ? "not waited for" : "not started", strerror(errno));
        return;
    }
    if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 0)
    {
        Checks++;
        Failures++;
        fprintf(stderr, "check failed: %s child status %#x\n", Name, Status);
    }
    else
    {
        Checks++;
    }
}

int main()
{
    TestNcCalcSize(FALSE, "WM_NCCALCSIZE FALSE RECT");
    TestNcCalcSize(TRUE, "WM_NCCALCSIZE TRUE params");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
