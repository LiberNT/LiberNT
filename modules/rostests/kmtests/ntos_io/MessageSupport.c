/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Message interrupts end in a resource conflict when there are too many
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "MessageSupport.h"

const KMT_MESSAGE_SUPPORT KmtMessageSupport = { FALSE, FALSE };
