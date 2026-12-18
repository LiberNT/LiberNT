/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects that IMMDevice::Activate makes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* "Microsoft.Audio.AudioClient Binder", a class of audioses.dll with IMMDeviceActivator */
static const CLSID CLSID_AudioClientBinder = { 0x41fccc3a, 0x1fa1, 0x4949, { 0x95, 0x3a, 0x6e, 0xe6, 0x1c, 0x46, 0xa4, 0xd1 } };

/* builder.c; the caller frees the path */
HRESULT reactos_wave_connector(const GUID *endpoint, WCHAR **path, ULONG *pin);

/* reactos_devicetopology.c */
HRESULT reactos_device_topology_create(MMDevice *device, IDeviceTopology **topology);
HRESULT reactos_filter_device_get(const WCHAR *id, IMMDevice **device);

/* guidbag.c: a property bag with one GUID, for IPersistPropertyBag::Load */
HRESULT guid_bag_create(const WCHAR *name, const GUID *guid, IPropertyBag **bag);
