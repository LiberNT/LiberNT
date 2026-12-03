/*
 * PROJECT:     LiberNT Host for SCM/SDDL/LSA Lookup APIs
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Transient object security descriptor queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#undef WIN32_NO_STATUS
#include "ntstatus.h"
#include "winternl.h"
#include "securityruntime.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(security);

NTSTATUS WINAPI
QueryTransientObjectSecurityDescriptor(TransientObject_Type ObjectType, LPCWSTR pszObjectPath,
                                       PSECURITY_DESCRIPTOR *ppSecurityDescriptor)
{
    TRACE("%d %s %p\n", ObjectType, debugstr_w(pszObjectPath), ppSecurityDescriptor);

    if (!pszObjectPath || !ppSecurityDescriptor)
        return STATUS_INVALID_PARAMETER;
    if ((ULONG)ObjectType > TransientObject_Type_Private || ObjectType == TransientObject_Type_MailSlot)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: no transient object security descriptor is stored, so every object is missing */
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

void WINAPI
FreeTransientObjectSecurityDescriptor(PSECURITY_DESCRIPTOR pSecurityDescriptor)
{
    LocalFree(pSecurityDescriptor);
}
