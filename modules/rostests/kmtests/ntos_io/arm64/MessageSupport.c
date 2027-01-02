/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows on ARM64 starts a device for any number of messages but may connect none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "../MessageSupport.h"

const KMT_MESSAGE_SUPPORT KmtMessageSupport = { TRUE, TRUE };
