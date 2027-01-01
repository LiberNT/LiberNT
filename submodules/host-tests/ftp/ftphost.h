/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names the FTP client defines that the C library of the host has too
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#define gethostname host_gethostname
#include <unistd.h>
#undef gethostname
#include <sys/stat.h>

#define _TIMEZONE_DEFINED
#define gettimeofday ftp_gettimeofday
#define sleep ftp_sleep
#define access ftp_access
#define getuid ftp_getuid
#define sig_t ftp_sig_t
#define uid_t ftp_uid_t
#define _popen popen
#define _pclose pclose
#define _timezone timezone
#define _daylight daylight
#define _tzset tzset
#ifndef O_BINARY
#define O_BINARY 0
#endif

static int _fmode;
