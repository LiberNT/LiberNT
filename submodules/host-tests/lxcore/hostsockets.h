/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Included before a source that uses winsock2.h: the host's names that it defines again get out of the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define fd_set HostFdSet
#define timeval HostTimeval
#define select HostSelect
#define u_long HostULong
#define ulong HostULongName
#define gethostname HostGetHostName
#include <pthread.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#undef fd_set
#undef timeval
#undef select
#undef u_long
#undef ulong
#undef gethostname
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
