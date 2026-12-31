/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The C library ahead of the socket headers, its own socket names set aside
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#define u_long HostULong
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#undef fd_set
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef select
#undef timeval
#undef u_long
