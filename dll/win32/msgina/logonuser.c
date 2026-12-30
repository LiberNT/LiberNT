/*
 * PROJECT:     LiberNT GINA
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the sign-in screen asks a user for a password
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef MSGINA_LOGONUSER_HOST
#include "msgina.h"
#endif

BOOL
IsLogonUserPasswordBlank(
    _In_ PCWSTR UserName)
{
    return IsUserPasswordBlank(UserName);
}
