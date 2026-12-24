/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     GetAdapterIdentifier
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#include "d3d9.hpp"

static const GUID D9IdentifierBase = { 0xD7B70EE0, 0x4340, 0x11CF, { 0xB0, 0x63, 0x00, 0x20, 0xAF, 0xC2, 0xCD, 0x35 } };

static constexpr UINT D9DriverNameFamilies = 6;

static constexpr DWORD D9IdentifierFlags = D3DENUM_WHQL_LEVEL | D3DENUM_NO_DRIVERVERSION;

static
BOOLEAN
D9DriverPath(
    _In_ D3DKMT_HANDLE KernelAdapter,
    _Out_ D3DKMT_UMDFILENAMEINFO* Name,
    _Out_writes_z_(Size) PSTR Driver,
    _In_ int Size)
{
    for (UINT Family = 0; Family < D9DriverNameFamilies; Family++)
    {
        if (!D9QueryUmdName(KernelAdapter, static_cast<KMTUMDVERSION>(Family), Name))
            continue;

        if (WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, Name->UmdFileName, -1, Driver, Size, nullptr,
                                nullptr) != 0)
        {
            return TRUE;
        }
        D9Trace(L"cannot convert the user mode driver name");
        return FALSE;
    }

    D9Trace(L"the kernel names no user mode driver for this adapter");
    return FALSE;
}

static
VOID
D9DriverFileVersion(
    _In_z_ PCWSTR Path,
    _Inout_ D3DADAPTER_IDENTIFIER9* Identifier)
{
    VS_FIXEDFILEINFO* Fixed = nullptr;
    UINT FixedSize = 0;
    DWORD Size;
    VOID* Block;

    Size = GetFileVersionInfoSizeExW(FILE_VER_GET_LOCALISED | FILE_VER_GET_NEUTRAL, Path, nullptr);
    if (Size == 0)
        return;

    Block = LocalAlloc(LPTR, Size);
    if (Block == nullptr)
        return;

    if (GetFileVersionInfoExW(FILE_VER_GET_LOCALISED | FILE_VER_GET_NEUTRAL, Path, 0, Size, Block) &&
        VerQueryValueW(Block, L"\\", reinterpret_cast<VOID**>(&Fixed), &FixedSize))
    {
        Identifier->DriverVersion.HighPart = static_cast<LONG>(Fixed->dwFileVersionMS);
        Identifier->DriverVersion.LowPart = Fixed->dwFileVersionLS;
    }
    LocalFree(Block);
}

static
BOOLEAN
D9RendersInSoftware(
    _In_ D3DKMT_HANDLE KernelAdapter)
{
    D3DKMT_ADAPTERTYPE Type = {};

    if (!NT_SUCCESS(D9QueryKernel(KernelAdapter, KMTQAITYPE_ADAPTERTYPE, &Type, sizeof(Type))))
        return FALSE;
    return Type.SoftwareDevice || (Type.DisplaySupported && !Type.RenderSupported && !Type.IndirectDisplayDevice);
}

static
DWORD
D9DeviceIdField(
    _In_z_ PCSTR DeviceId,
    _In_z_ PCSTR Key)
{
    PCSTR Found = strstr(DeviceId, Key);

    return Found != nullptr ? strtoul(Found + strlen(Key), nullptr, 16) : 0;
}

static
BOOLEAN
D9DescribeFromDisplayDevice(
    _In_ const D9Adapter* Adapter,
    _Inout_ D3DADAPTER_IDENTIFIER9* Identifier)
{
    DISPLAY_DEVICEA Device;

    for (DWORD Index = 0;; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesA(nullptr, Index, &Device, 0))
            return FALSE;
        if (_stricmp(Device.DeviceName, Adapter->DeviceName) != 0 || Device.DeviceString[0] == '\0')
            continue;
        strcpy_s(Identifier->Description, Device.DeviceString);
        strcpy_s(Identifier->DeviceName, Device.DeviceName);
        Identifier->VendorId = D9DeviceIdField(Device.DeviceID, "VEN_");
        Identifier->DeviceId = D9DeviceIdField(Device.DeviceID, "DEV_");
        Identifier->SubSysId = D9DeviceIdField(Device.DeviceID, "SUBSYS_");
        Identifier->Revision = D9DeviceIdField(Device.DeviceID, "REV_");
        return TRUE;
    }
}

static
VOID
D9DescribeAdapter(
    _In_ const D9Adapter* Adapter,
    _In_ DWORD Flags,
    _Out_ D3DADAPTER_IDENTIFIER9* Identifier)
{
    RxAdapterIdentity* Identity = new (std::nothrow) RxAdapterIdentity;
    D3DKMT_UMDFILENAMEINFO Name;
    BOOLEAN Known = FALSE;
    CHAR BaseName[sizeof(Identifier->Driver)];
    PCSTR Slash;
    DWORD Mix[2];

    ZeroMemory(Identifier, sizeof(*Identifier));

    if (Identity != nullptr && RxReadAdapterIdentity(Adapter->AdapterLuid, Adapter->SourceId, Identity))
    {
        Identifier->VendorId = Identity->VendorId;
        Identifier->DeviceId = Identity->DeviceId;
        Identifier->SubSysId = Identity->SubSysId;
        Identifier->Revision = Identity->Revision;
        Known = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, Identity->Description, -1, Identifier->Description,
                                    sizeof(Identifier->Description), nullptr, nullptr) != 0 &&
                WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, Identity->DeviceName, -1, Identifier->DeviceName,
                                    sizeof(Identifier->DeviceName), nullptr, nullptr) != 0;
    }
    delete Identity;
    if (!Known)
        Known = D9DescribeFromDisplayDevice(Adapter, Identifier);

    if (Known)
    {
        if (D9DriverPath(Adapter->KernelAdapter, &Name, Identifier->Driver, sizeof(Identifier->Driver)) &&
            (Flags & D3DENUM_NO_DRIVERVERSION) == 0)
        {
            D9DriverFileVersion(Name.UmdFileName, Identifier);
        }

        Slash = strrchr(Identifier->Driver, '\\');
        if (Slash != nullptr)
        {
            strcpy_s(BaseName, Slash + 1);
            strcpy_s(Identifier->Driver, BaseName);
        }

        if (D9RendersInSoftware(Adapter->KernelAdapter))
        {
            Identifier->VendorId = 0x1414;
            Identifier->DeviceId = 0x008C;
            Identifier->SubSysId = 0;
            Identifier->Revision = 0;
            strcpy_s(Identifier->Description, "Microsoft Basic Render Driver");
            strcpy_s(Identifier->Driver, "d3d10warp.dll");
        }
    }

    Identifier->DeviceIdentifier = D9IdentifierBase;
    Identifier->DeviceIdentifier.Data1 ^= Identifier->VendorId;
    Identifier->DeviceIdentifier.Data2 ^= LOWORD(Identifier->DeviceId);
    Identifier->DeviceIdentifier.Data3 ^= HIWORD(Identifier->DeviceId);
    memcpy(Mix, Identifier->DeviceIdentifier.Data4, sizeof(Mix));
    Mix[0] ^= Identifier->DriverVersion.LowPart ^ Identifier->SubSysId;
    Mix[1] ^= static_cast<DWORD>(Identifier->DriverVersion.HighPart) ^ Identifier->Revision;
    memcpy(Identifier->DeviceIdentifier.Data4, Mix, sizeof(Mix));

    /* No WHQL lookup is made any more; asking for the level reports a signed driver */
    Identifier->WHQLLevel = (Flags & D3DENUM_WHQL_LEVEL) != 0;
}

STDMETHODIMP
D9Enum::GetAdapterIdentifier(
    _In_ UINT Adapter,
    _In_ DWORD Flags,
    _Out_ D3DADAPTER_IDENTIFIER9* Identifier)
{
    D9LockScope Scope(&Lock);

    if ((Flags & ~D9IdentifierFlags) != 0)
    {
        D9_TRACE_ONCE(L"GetAdapterIdentifier: invalid flags 0x%08lX", Flags);
        return D3DERR_INVALIDCALL;
    }
    if (Adapter >= AdapterCount)
    {
        D9_TRACE_ONCE(L"GetAdapterIdentifier: adapter %u does not exist", Adapter);
        return D3DERR_INVALIDCALL;
    }

    D9DescribeAdapter(&Adapters[Adapter], Flags, Identifier);
    return S_OK;
}
