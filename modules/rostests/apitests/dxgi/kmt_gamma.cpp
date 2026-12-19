/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Gamma ramps set through the kernel on a display, with or without gamma support
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#define WIN32_NO_STATUS
#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <ntstatus.h>
#include <d3dkmthk.h>

#define LOAD(Type, Name) Type Name = reinterpret_cast<Type>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMT" #Name))

static void FillDxgi(D3DDDI_GAMMA_RAMP_DXGI_1 *Ramp)
{
    ZeroMemory(Ramp, sizeof(*Ramp));
    Ramp->Scale.Red = Ramp->Scale.Green = Ramp->Scale.Blue = 1.0f;
    for (UINT i = 0; i < ARRAYSIZE(Ramp->GammaCurve); ++i)
        Ramp->GammaCurve[i].Red = Ramp->GammaCurve[i].Green = Ramp->GammaCurve[i].Blue = min(i / 255.0f, 1.0f);
}

START_TEST(kmt_gamma)
{
    LOAD(PFND3DKMT_OPENADAPTERFROMGDIDISPLAYNAME, OpenAdapterFromGdiDisplayName);
    LOAD(PFND3DKMT_CREATEDEVICE, CreateDevice);
    LOAD(PFND3DKMT_DESTROYDEVICE, DestroyDevice);
    LOAD(PFND3DKMT_CLOSEADAPTER, CloseAdapter);
    LOAD(PFND3DKMT_SETGAMMARAMP, SetGammaRamp);
    LOAD(PFND3DKMT_QUERYADAPTERINFO, QueryAdapterInfo);
    static const UINT Sizes[] = {0, 1, sizeof(D3DDDI_GAMMA_RAMP_RGB256x3x16), sizeof(D3DDDI_GAMMA_RAMP_DXGI_1), 0x4000};
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    DISPLAY_DEVICEW Display = {sizeof(Display)};
    D3DKMT_CREATEDEVICE Create = {};
    D3DKMT_WDDM_1_2_CAPS Caps = {};
    D3DKMT_QUERYADAPTERINFO Query = {};
    static union
    {
        D3DDDI_GAMMA_RAMP_RGB256x3x16 Rgb;
        D3DDDI_GAMMA_RAMP_DXGI_1 Dxgi;
        BYTE Bytes[0x4000];
    } Ramp;

    for (DWORD Index = 0; EnumDisplayDevicesW(NULL, Index, &Display, 0); ++Index)
    {
        if (Display.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            lstrcpynW(Open.DeviceName, Display.DeviceName, ARRAYSIZE(Open.DeviceName));
            break;
        }
    }
    if (OpenAdapterFromGdiDisplayName(&Open))
    {
        skip("No display\n");
        return;
    }
    Create.hAdapter = Open.hAdapter;
    ok_ntstatus(CreateDevice(&Create), STATUS_SUCCESS);
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_WDDM_1_2_CAPS;
    Query.pPrivateDriverData = &Caps;
    Query.PrivateDriverDataSize = sizeof(Caps);
    ok_ntstatus(QueryAdapterInfo(&Query), STATUS_SUCCESS);
    for (UINT i = 0; i < 256; ++i)
        Ramp.Rgb.Red[i] = Ramp.Rgb.Green[i] = Ramp.Rgb.Blue[i] = static_cast<USHORT>(i * 257);

    for (UINT Source = 0; Source < 17; Source += Source ? 15 : 1)
        for (UINT Type = 0; Type < 8; ++Type)
            for (UINT i = 0; i < ARRAYSIZE(Sizes); ++i)
                for (UINT Null = 0; Null < 2; ++Null)
                {
                    D3DKMT_SETGAMMARAMP Set = {Create.hDevice, Source, static_cast<D3DDDI_GAMMARAMP_TYPE>(Type)};
                    BOOL Rgb = Type == D3DDDI_GAMMARAMP_RGB256x3x16 && Sizes[i] == sizeof(Ramp.Rgb) && Caps.SupportGammaRamp;
                    BOOL Dxgi = Type == D3DDDI_GAMMARAMP_DXGI_1 && Sizes[i] == sizeof(Ramp.Dxgi);
                    NTSTATUS Expected = !Null && !Source && (Rgb || Dxgi) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
                    NTSTATUS Status;

                    if (Source == 1 && !Null && (Rgb || Dxgi))
                        continue;
                    if (Dxgi)
                        FillDxgi(&Ramp.Dxgi);
                    Set.pGammaRampRgb256x3x16 = Null ? NULL : &Ramp.Rgb;
                    Set.Size = Sizes[i];
                    Status = SetGammaRamp(&Set);
                    ok(Status == Expected, "source %u, type %u, size %#x, null %u: %#lx, expected %#lx\n",
                       Source, Type, Sizes[i], Null, Status, Expected);
                }
    D3DKMT_DESTROYDEVICE Destroy = {Create.hDevice};
    D3DKMT_CLOSEADAPTER Close = {Open.hAdapter};
    ok_ntstatus(DestroyDevice(&Destroy), STATUS_SUCCESS);
    ok_ntstatus(CloseAdapter(&Close), STATUS_SUCCESS);
}
