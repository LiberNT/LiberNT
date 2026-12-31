/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The frame of every call that a socket's provider answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ws2_32.h>

/* Returns NULL and the reason when the library is not started or the handle is no socket */
PWSSOCKET
WsSockBeginCall(
    _In_ SOCKET Handle,
    _Out_ PINT Error);

/* The same for a call that can complete later: its provider needs the thread to run a completion routine */
PWSSOCKET
WsSockBeginOverlappedCall(
    _In_ SOCKET Handle,
    _Out_ LPWSATHREADID *ThreadId,
    _Out_ PINT Error);

/* Lets go of the socket; the reason of a failure becomes the last error, a success clears the last error */
INT
WsSockEndCall(
    _In_opt_ PWSSOCKET Socket,
    _In_ BOOL Failed,
    _In_ INT Error);
