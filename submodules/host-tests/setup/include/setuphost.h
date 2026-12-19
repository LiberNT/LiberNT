/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The host C library, with the names it shares with winsock2.h out of the way of the Setup sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define timeval host_timeval
#define u_char host_u_char
#define u_short host_u_short
#define u_int host_u_int
#define u_long host_u_long
#define fd_set host_fd_set
#define select host_select
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#undef timeval
#undef u_char
#undef u_short
#undef u_int
#undef u_long
#undef fd_set
#undef select
