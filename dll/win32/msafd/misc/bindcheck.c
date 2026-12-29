/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks before a socket is bound: the address family and the two sharing options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <msafd.h>
#include "bindcheck.h"

/* The caller has checked the length, so the family can be read */
INT
MsafdCheckBindFamily(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const struct sockaddr *Name)
{
    return Name->sa_family == Socket->SharedData->AddressFamily ? NO_ERROR : WSAEAFNOSUPPORT;
}

INT
MsafdSetShareOption(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Option,
    _In_reads_bytes_opt_(Length) const CHAR *Value,
    _In_ INT Length)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    BOOL Enable;

    if (Length < (INT)sizeof(Enable))
        return WSAEFAULT;

    CopyMemory(&Enable, Value, sizeof(Enable));
    if (Enable && (Option == SO_REUSEADDR ? Shared->ExclusiveAddressUse : Shared->ReuseAddresses))
        return WSAEINVAL;

    if (Option == SO_REUSEADDR)
        Shared->ReuseAddresses = Enable != FALSE;
    else
        Shared->ExclusiveAddressUse = Enable != FALSE;
    return NO_ERROR;
}
