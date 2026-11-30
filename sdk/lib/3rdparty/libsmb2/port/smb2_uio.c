/* -*-  mode:c; tab-width:8; c-basic-offset:8; indent-tabs-mode:nil;  -*- */
/*
   Copyright (C) 2026 by Eitan Hadar <eitanhadar4@gmail.com>

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU Lesser General Public License as published by
   the Free Software Foundation; either version 2.1 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public License
   along with this program; if not, see <http://www.gnu.org/licenses/>.
*/

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winsock2.h>

#include <errno.h>
#include <stddef.h>

#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef SSIZE_T ssize_t;
#endif

/* SMB2_MAX_VECTORS in libsmb2-private.h: the most vectors socket.c ever hands over. */
#define SMB2_UIO_MAX_VECTORS 256

/* Field order and types of struct iovec in compat.h. */
struct smb2_uio_iovec {
    unsigned long iov_len;
    void *iov_base;
};

/* socket.c tests the write errors against errno, and compat.h names the fatal ones with their Winsock codes. */
static int
map_error(int error)
{
    if (error == WSAEWOULDBLOCK) {
        return EAGAIN;
    }
    if (error == WSAEINTR) {
        return EINTR;
    }
    return error;
}

static int
fill_buffers(WSABUF *buffers, const struct smb2_uio_iovec *iov, int iovcnt)
{
    int i;

    if (iovcnt <= 0) {
        return 0;
    }
    if (iovcnt > SMB2_UIO_MAX_VECTORS) {
        errno = EINVAL;
        WSASetLastError(WSAEINVAL);
        return -1;
    }
    for (i = 0; i < iovcnt; i++) {
        buffers[i].len = iov[i].iov_len;
        buffers[i].buf = iov[i].iov_base;
    }
    return iovcnt;
}

ssize_t
readv(SOCKET socket, const struct smb2_uio_iovec *iov, int iovcnt)
{
    WSABUF buffers[SMB2_UIO_MAX_VECTORS];
    DWORD taken = 0, flags = 0;
    int count = fill_buffers(buffers, iov, iovcnt);

    if (count <= 0) {
        return count;
    }
    if (WSARecv(socket, buffers, (DWORD)count, &taken, &flags, NULL, NULL) == SOCKET_ERROR) {
        errno = map_error(WSAGetLastError());
        return -1;
    }
    return (ssize_t)taken;
}

ssize_t
writev(SOCKET socket, const struct smb2_uio_iovec *iov, int iovcnt)
{
    WSABUF buffers[SMB2_UIO_MAX_VECTORS];
    DWORD sent = 0;
    int count = fill_buffers(buffers, iov, iovcnt);

    if (count <= 0) {
        return count;
    }
    if (WSASend(socket, buffers, (DWORD)count, &sent, 0, NULL, NULL) == SOCKET_ERROR) {
        errno = map_error(WSAGetLastError());
        return -1;
    }
    return (ssize_t)sent;
}
