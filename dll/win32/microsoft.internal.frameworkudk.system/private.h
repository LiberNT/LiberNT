/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Functions shared between the source files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

HRESULT __cdecl DxPrivates_WarpPalCreateExtensionFactory(IUnknown *Device, void **Factory);
HRESULT __cdecl DxPrivates_WarpPalGetDeviceCaps(INT Capability, INT *Value);
HRESULT __cdecl DxPrivates_PartnerDeviceFromDevice(IUnknown *Device, void **Partner);
HRESULT __cdecl InputPrivates_InputSite_GetForInputSink(HANDLE Sink, IUnknown **Site);
HRESULT __cdecl InputPrivates_GetActivationConfiguration(IUnknown *Site, void **Configuration);
HRESULT __cdecl TextInput_SetTextPrediction(HWND Window, INT Enabled);
HRESULT __cdecl TextInput_SetKeyboardSkin(INT Skin, HWND Window);
