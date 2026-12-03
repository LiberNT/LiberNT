/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Request shared by the IoCompletionRundown test driver and its caller
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#define IO_COMPLETION_RUNDOWN_DEVICE L"Kmtest-IoCompletionRundownProbe"
#define IO_COMPLETION_RUNDOWN_RUN 1
#define IOCTL_IO_COMPLETION_RUNDOWN_PEND CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_BUFFERED, FILE_ANY_ACCESS)
