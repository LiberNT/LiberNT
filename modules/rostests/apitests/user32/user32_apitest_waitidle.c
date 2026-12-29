/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helper process that waits for input once for the WaitForInputIdle test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include "waitidle.h"

int WINAPI
wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    HANDLE Step, Done;
    MSG Message;

    Step = OpenEventW(SYNCHRONIZE, FALSE, WAITIDLE_STEP_EVENT);
    Done = OpenEventW(EVENT_MODIFY_STATE, FALSE, WAITIDLE_DONE_EVENT);
    if (!Step || !Done)
        return 1;

    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(Done);
    WaitForSingleObject(Step, INFINITE);

    if (lpCmdLine[0] == L'g')
    {
        SetTimer(NULL, 0, USER_TIMER_MINIMUM, NULL);
        GetMessageW(&Message, NULL, 0, 0);
    }
    else
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
    }
    SetEvent(Done);
    WaitForSingleObject(Step, INFINITE);

    PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetEvent(Done);
    WaitForSingleObject(Step, INFINITE);
    return 0;
}
