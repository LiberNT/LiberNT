/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Functions shared between the source files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

HRESULT WINAPI DxPrivates_WarpPalCreateExtensionFactory(IUnknown *Device, void **Factory);
HRESULT WINAPI DxPrivates_WarpPalGetDeviceCaps(INT Capability, INT *Value);
HRESULT WINAPI DxPrivates_PartnerDeviceFromDevice(IUnknown *Device, void **Partner);
HRESULT WINAPI InputPrivates_InputSite_GetForInputSink(HANDLE Sink, IUnknown **Site);
HRESULT WINAPI InputPrivates_GetActivationConfiguration(IUnknown *Site, void **Configuration);
HRESULT WINAPI TextInput_SetTextPrediction(HWND Window);
HRESULT WINAPI TextInput_SetKeyboardSkin(INT Skin, HWND Window);
