/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NT status of what the SMB library reported
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <errno.h>
#include <winerror.h>

#include "status.h"

#define NT(Value) ((int)(Value))

/* A command's callback reports an NTSTATUS, a local failure a negative errno or a negative
 * Winsock error: no error status lies between them and zero */
#define SMBC_LOWEST_LOCAL_ERROR (-0xFFFF)

int
SmbcStatusFromLibrary(int Status, unsigned int NtError)
{
    if (Status >= 0 || Status < SMBC_LOWEST_LOCAL_ERROR)
        return Status;
    if (NtError >= 0xC0000000u)
        return NT(NtError);
    switch (-Status)
    {
    case ETIMEDOUT:
    case WSAETIMEDOUT:
        return NT(0xC00000B5);  /* STATUS_IO_TIMEOUT */
    case ECONNREFUSED:
    case WSAECONNREFUSED:
        return NT(0xC0000236);  /* STATUS_CONNECTION_REFUSED */
    case EHOSTUNREACH:
    case ENETUNREACH:
    case ENETDOWN:
    case WSAEHOSTUNREACH:
    case WSAENETUNREACH:
    case WSAENETDOWN:
        return NT(0xC000023C);  /* STATUS_NETWORK_UNREACHABLE */
    case EACCES:
    case EPERM:
    case WSAEACCES:
        return NT(0xC0000022);  /* STATUS_ACCESS_DENIED */
    case ENOMEM:
    case WSAENOBUFS:
        return NT(0xC000009A);  /* STATUS_INSUFFICIENT_RESOURCES */
    case ENOENT:
        return NT(0xC0000034);  /* STATUS_OBJECT_NAME_NOT_FOUND */
    case EINVAL:
    case WSAEINVAL:
        return NT(0xC000000D);  /* STATUS_INVALID_PARAMETER */
    case ENOSYS:
    case EOPNOTSUPP:
    case WSAEOPNOTSUPP:
        return NT(0xC00000BB);  /* STATUS_NOT_SUPPORTED */
    case EIO:
    case EPIPE:
    case ENOTCONN:
    case ECONNRESET:
    case ECONNABORTED:
    case WSAENOTCONN:
    case WSAECONNRESET:
    case WSAECONNABORTED:
    case WSAENOTSOCK:
        return NT(0xC000020C);  /* STATUS_CONNECTION_DISCONNECTED */
    default:
        return NT(0xC0000001);  /* STATUS_UNSUCCESSFUL */
    }
}
