/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helper process that waits for input in the WaitForInputIdle test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include "waitidle.h"

int WINAPI
wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    PCWSTR Next;
    HANDLE Step, Done;
    MSG Message;

    Step = OpenEventW(SYNCHRONIZE, FALSE, WAITIDLE_STEP_EVENT);
    Done = OpenEventW(EVENT_MODIFY_STATE, FALSE, WAITIDLE_DONE_EVENT);
    if (!Step || !Done)
        return 1;

    for (Next = WAITIDLE_STEPS; *Next; Next++)
    {
        WaitForSingleObject(Step, INFINITE);
        switch (*Next)
        {
            case WAITIDLE_PEEK:
                PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0);
                while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                    DispatchMessageW(&Message);
                break;

            case WAITIDLE_GET_POSTED:
                PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0);
                if (GetMessageW(&Message, NULL, 0, 0) == -1)
                    return 2;
                break;

            case WAITIDLE_GET:
                do
                {
                    if (GetMessageW(&Message, NULL, 0, 0) == -1)
                        return 2;
                } while (Message.message != WAITIDLE_RELEASE);
                break;

            case WAITIDLE_WAIT_MESSAGE:
                do
                {
                    if (!WaitMessage())
                        return 2;
                } while (!PeekMessageW(&Message, NULL, WAITIDLE_RELEASE, WAITIDLE_RELEASE, PM_REMOVE | PM_NOYIELD));
                break;

            case WAITIDLE_MSG_WAIT:
                do
                {
                    if (MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT) == WAIT_FAILED)
                        return 2;
                } while (!PeekMessageW(&Message, NULL, WAITIDLE_RELEASE, WAITIDLE_RELEASE, PM_REMOVE | PM_NOYIELD));
                break;
        }
        SetEvent(Done);
    }
    WaitForSingleObject(Step, INFINITE);
    return 0;
}
