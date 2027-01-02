/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     C interface to Windows.Management.Deployment.PackageManager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hstring.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _DEPLOYED_PACKAGE
{
    HSTRING Name;
    HSTRING FamilyName;
    HSTRING FullName;
    HSTRING DisplayName;
    HSTRING Publisher;
    USHORT Version[4];
} DEPLOYED_PACKAGE;

HRESULT ListDeployedPackages(DEPLOYED_PACKAGE **Packages, UINT32 *Count);
void FreeDeployedPackages(DEPLOYED_PACKAGE *Packages, UINT32 Count);
HRESULT RemoveDeployedPackage(PCWSTR FullName, HSTRING *ErrorText);

#ifdef __cplusplus
}
#endif
