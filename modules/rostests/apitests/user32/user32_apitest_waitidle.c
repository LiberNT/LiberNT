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
        return WAITIDLE_NO_EVENT;

    for (Next = WAITIDLE_STEPS; *Next; Next++)
    {
        if (WaitForSingleObject(Step, INFINITE) != WAIT_OBJECT_0)
            return WAITIDLE_WAIT_FAILED;
        switch (*Next)
        {
            case WAITIDLE_PEEK:
                if (!PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0))
                    return WAITIDLE_POST_FAILED;
                while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                    DispatchMessageW(&Message);
                break;

            case WAITIDLE_GET_POSTED:
                if (!PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0))
                    return WAITIDLE_POST_FAILED;
                if (GetMessageW(&Message, NULL, 0, 0) == -1)
                    return WAITIDLE_WAIT_FAILED;
                break;

            case WAITIDLE_GET:
                do
                {
                    if (GetMessageW(&Message, NULL, 0, 0) == -1)
                        return WAITIDLE_WAIT_FAILED;
                } while (Message.message != WAITIDLE_RELEASE);
                break;

            case WAITIDLE_WAIT_MESSAGE:
                do
                {
                    if (!WaitMessage())
                        return WAITIDLE_WAIT_FAILED;
                } while (!PeekMessageW(&Message, NULL, WAITIDLE_RELEASE, WAITIDLE_RELEASE, PM_REMOVE | PM_NOYIELD));
                break;

            case WAITIDLE_MSG_WAIT:
                do
                {
                    if (MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT) == WAIT_FAILED)
                        return WAITIDLE_WAIT_FAILED;
                } while (!PeekMessageW(&Message, NULL, WAITIDLE_RELEASE, WAITIDLE_RELEASE, PM_REMOVE | PM_NOYIELD));
                break;
        }
        if (!SetEvent(Done))
            return WAITIDLE_SIGNAL_FAILED;
    }
    return WaitForSingleObject(Step, INFINITE) == WAIT_OBJECT_0 ? 0 : WAITIDLE_WAIT_FAILED;
}
