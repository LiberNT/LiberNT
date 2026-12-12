/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Quick access navigation pins
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#pragma once

#include <atlbase.h>
#include <atlsimpcoll.h>
#include <atlstr.h>

class CCabinetWindow;

typedef ATL::CSimpleArray<ATL::CStringW> CabinetPinKeys;

HRESULT CabinetPins_GetRoot(PIDLIST_ABSOLUTE *root);
HRESULT CabinetPins_Read(CabinetPinKeys &keys);
HRESULT CabinetPins_OpenItem(PCWSTR key, IShellItem **item);
HRESULT CabinetPins_Insert(const CabinetPinKeys &folders, PCWSTR before);
HRESULT CabinetPins_Remove(HWND window, PCWSTR key);

IDropTarget *CabinetPins_CreateTarget(CCabinetWindow *window, HWND tree);
void CabinetPins_DetachTarget(IDropTarget *target);
