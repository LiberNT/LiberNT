/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers an unpacked application package for the lntget tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

LONG SetDeveloperMode(DWORD Value, DWORD *Previous);
HRESULT RegisterTestPackage(PCWSTR Directory, PCSTR Name, PCSTR Version, PCSTR DisplayName);
HRESULT RemoveRegisteredPackage(PCWSTR FullName);
HRESULT QueryRegisteredPackage(PCWSTR FullName, BOOL *Registered);
void DeleteTestPackage(PCWSTR Directory);
