/*
 * PROJECT:     ReactX shared runtime code
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     The adapter identity the display configuration hands the Direct3D 9 family of runtimes
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#pragma once

struct RxAdapterIdentity
{
    DWORD VendorId;
    DWORD DeviceId;
    DWORD SubSysId;
    DWORD Revision;
    UINT DriverModel;
    WCHAR Description[400];
    WCHAR DeviceName[198];
};

static constexpr UINT RxDefaultDriverModel = 1000;

static constexpr UINT32 RxAnySource = 0xFFFFFFFF;

BOOLEAN
RxReadAdapterIdentity(
    _In_ const LUID& AdapterLuid,
    _In_ UINT32 SourceId,
    _Out_ RxAdapterIdentity* Identity);
