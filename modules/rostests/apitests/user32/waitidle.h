/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names shared by the WaitForInputIdle test and its helper process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WAITIDLE_STEP_EVENT L"WaitForInputIdleStep"
#define WAITIDLE_DONE_EVENT L"WaitForInputIdleDone"
#define WAITIDLE_RELEASE    WM_APP

#define WAITIDLE_PEEK         L'p'
#define WAITIDLE_GET_POSTED   L'q'
#define WAITIDLE_GET          L'g'
#define WAITIDLE_WAIT_MESSAGE L'w'
#define WAITIDLE_MSG_WAIT     L'm'

#define WAITIDLE_STEPS          L"pgwmqp"
#define WAITIDLE_BLOCKING_STEPS L"gwm"
