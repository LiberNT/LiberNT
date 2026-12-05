/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WFP listen authorization of a WSK socket, declarations
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#ifndef _KMTEST_WFP_LISTEN_H_
#define _KMTEST_WFP_LISTEN_H_

#define IOCTL_WFPLISTEN_RUN 1
#define IOCTL_WFPLISTEN_BIND_REDIRECT 2
#define IOCTL_WFPLISTEN_START_REDIRECT_V6 3
#define IOCTL_WFPLISTEN_STOP_REDIRECT_V6 4

#define WFPLISTEN_PORT 47361
#define WFPLISTEN_REDIRECT_PORT 47362

#endif
