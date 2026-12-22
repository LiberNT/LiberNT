/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 9 names the basic renderer on a display whose adapter cannot render
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3dkmthk.h>
#include <wine/test.h>

static BOOL DrawnBySoftware(const char *DeviceName)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {0};
    D3DKMT_QUERYADAPTERINFO Query = {0};
    D3DKMT_CLOSEADAPTER Close = {0};
    D3DKMT_ADAPTERTYPE Type = {0};
    NTSTATUS Status;

    MultiByteToWideChar(CP_ACP, 0, DeviceName, -1, Open.DeviceName, ARRAY_SIZE(Open.DeviceName));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    ok(!Status, "%s: open: %#lx\n", DeviceName, Status);
    if (Status)
        return FALSE;
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_ADAPTERTYPE;
    Query.pPrivateDriverData = &Type;
    Query.PrivateDriverDataSize = sizeof(Type);
    Status = D3DKMTQueryAdapterInfo(&Query);
    ok(!Status, "%s: adapter type: %#lx\n", DeviceName, Status);
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return !Status && (Type.SoftwareDevice ||
                       (Type.DisplaySupported && !Type.RenderSupported && !Type.IndirectDisplayDevice));
}

START_TEST(adapter_identity)
{
    D3DADAPTER_IDENTIFIER9 Identifier;
    IDirect3D9 *D3d9;
    UINT i, Checked = 0;
    HRESULT hr;

    D3d9 = Direct3DCreate9(D3D_SDK_VERSION);
    ok(D3d9 != NULL, "Direct3DCreate9 failed\n");
    if (!D3d9)
        return;
    for (i = 0; i < IDirect3D9_GetAdapterCount(D3d9); ++i)
    {
        memset(&Identifier, 0, sizeof(Identifier));
        hr = IDirect3D9_GetAdapterIdentifier(D3d9, i, 0, &Identifier);
        ok(hr == D3D_OK, "adapter %u: %#lx\n", i, hr);
        if (FAILED(hr) || !DrawnBySoftware(Identifier.DeviceName))
            continue;
        ++Checked;
        ok(Identifier.VendorId == 0x1414 && Identifier.DeviceId == 0x8c, "adapter %u: %04lx:%04lx\n", i,
           Identifier.VendorId, Identifier.DeviceId);
        ok(!Identifier.SubSysId && !Identifier.Revision, "adapter %u: subsystem %#lx, revision %#lx\n", i,
           Identifier.SubSysId, Identifier.Revision);
        ok(!strcmp(Identifier.Description, "Microsoft Basic Render Driver"), "adapter %u: %s\n", i,
           Identifier.Description);
        ok(!strcmp(Identifier.Driver, "d3d10warp.dll"), "adapter %u: driver %s\n", i, Identifier.Driver);
    }
    if (!Checked)
        skip("no display is drawn by the basic renderer\n");
    IDirect3D9_Release(D3d9);
}
