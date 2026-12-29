/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks before a socket is bound: the address family and the two sharing options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

INT
MsafdCheckBindFamily(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const struct sockaddr *Name);

INT
MsafdSetShareOption(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Option,
    _In_reads_bytes_opt_(Length) const CHAR *Value,
    _In_ INT Length);
