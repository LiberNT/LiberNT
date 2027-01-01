/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the shared exception code raises and unwinds on x86
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTLP_FRAME_WALK_COUNTS_SKIPPED_FRAMES
#define RTLP_RAISE_STATUS_FLAGS EXCEPTION_NONCONTINUABLE
#define RTLP_EXECUTE_HANDLER_TAKES_ROUTINE

typedef struct _DISPATCHER_CONTEXT
{
    PEXCEPTION_REGISTRATION_RECORD RegistrationPointer;
} DISPATCHER_CONTEXT, *PDISPATCHER_CONTEXT;
