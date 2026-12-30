/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Predefined system stores that have no registry key yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <winreg.h>
#include <winuser.h>
#include "crypt32_private.h"

typedef struct _PREDEFINED_STORE
{
    PCWSTR Name;
    BOOL UserOnly;
    BOOL UserWritable;
} PREDEFINED_STORE;

static const PREDEFINED_STORE PredefinedStores[] =
{
    { L"My", FALSE, TRUE },
    { L"Request", FALSE, TRUE },
    { L"Root", FALSE, FALSE },
    { L"Trust", FALSE, FALSE },
    { L"CA", FALSE, FALSE },
    { L"Disallowed", FALSE, FALSE },
    { L"AuthRoot", FALSE, FALSE },
    { L"ClientAuthIssuer", FALSE, FALSE },
    { L"TrustedPeople", FALSE, FALSE },
    { L"TrustedPublisher", FALSE, FALSE },
    { L"TrustedDevices", TRUE, FALSE }
};

static const PREDEFINED_STORE *
FindPredefinedStore(PCWSTR Name, DWORD Location)
{
    ULONG i;

    if (Location != CERT_SYSTEM_STORE_CURRENT_USER && Location != CERT_SYSTEM_STORE_LOCAL_MACHINE)
        return NULL;
    for (i = 0; i < ARRAYSIZE(PredefinedStores); i++)
    {
        if (!lstrcmpiW(PredefinedStores[i].Name, Name))
        {
            if (PredefinedStores[i].UserOnly && Location != CERT_SYSTEM_STORE_CURRENT_USER)
                return NULL;
            return &PredefinedStores[i];
        }
    }
    return NULL;
}

HCERTSTORE
CRYPT_OpenMissingSystemStore(PCWSTR Name, DWORD Flags)
{
    const DWORD Location = Flags & CERT_SYSTEM_STORE_LOCATION_MASK;
    const PREDEFINED_STORE *Store;

    assert(Name != NULL);
    if (!(Flags & CERT_STORE_OPEN_EXISTING_FLAG) || (Flags & CERT_STORE_DELETE_FLAG))
        return NULL;
    if (GetLastError() != ERROR_FILE_NOT_FOUND)
        return NULL;
    Store = FindPredefinedStore(Name, Location);
    if (Store == NULL)
        return NULL;
    if (Store->UserWritable && Location == CERT_SYSTEM_STORE_CURRENT_USER && !(Flags & CERT_STORE_READONLY_FLAG))
        return CertOpenStore(CERT_STORE_PROV_SYSTEM_REGISTRY_W, 0, 0, Flags & ~CERT_STORE_OPEN_EXISTING_FLAG, Name);
    return CertOpenStore(CERT_STORE_PROV_COLLECTION, 0, 0, CERT_STORE_CREATE_NEW_FLAG, NULL);
}
