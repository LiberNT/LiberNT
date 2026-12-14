/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter engine service state test, shared definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _WFP_STATE_H_
#define _WFP_STATE_H_

#define IOCTL_WFPSTATE_SUBSCRIBE    1
#define IOCTL_WFPSTATE_QUERY        2
#define IOCTL_WFPSTATE_UNSUBSCRIBE  3

#define WFPSTATE_MAX_CHANGES 16

typedef struct _WFPSTATE_REPORT
{
    ULONG Current;
    ULONG Count;
    ULONG WrongContext;
    ULONG WrongIrql;
    ULONG Mismatched;
    ULONG Changes[WFPSTATE_MAX_CHANGES];
} WFPSTATE_REPORT, *PWFPSTATE_REPORT;

#endif
