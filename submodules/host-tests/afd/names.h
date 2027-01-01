/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Included first: the C library of the host keeps its names of sockets and types out of the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define ulong   host_ulong
#define u_long  host_u_long
#define fd_set  host_fd_set
#define timeval host_timeval
#define select  host_select
#include <stdlib.h>
#include <sys/types.h>
#undef ulong
#undef u_long
#undef fd_set
#undef timeval
#undef select
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
