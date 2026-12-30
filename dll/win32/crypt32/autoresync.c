/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Automatic registry store refresh on a new enumeration or search
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include "crypt32_private.h"

BOOL
CRYPT_EnableAutoResync(LONG *Enabled)
{
    LONG Previous;

    assert(Enabled != NULL);
    Previous = InterlockedExchange(Enabled, TRUE);
    assert(Previous == FALSE || Previous == TRUE);
    SetLastError(CRYPT_E_NOT_FOUND);
    return TRUE;
}

BOOL
CRYPT_AutoResync(LONG *Enabled, PFN_CERT_STORE_PROV_CONTROL Control, HCERTSTOREPROV Provider)
{
    LONG Active;

    assert(Enabled != NULL);
    assert(Control != NULL);
    assert(Provider != NULL);
    Active = InterlockedCompareExchange(Enabled, FALSE, FALSE);
    assert(Active == FALSE || Active == TRUE);
    if (!Active)
        return TRUE;
    return Control(Provider, 0, CERT_STORE_CTRL_RESYNC, NULL);
}
