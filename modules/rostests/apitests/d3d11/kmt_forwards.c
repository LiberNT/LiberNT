/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the legacy D3DKMT entry points d3d11 exports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3dkmthk.h>

typedef NTSTATUS (APIENTRY *PKMTFUNC)(void *);

static HMODULE D3d11;

static PKMTFUNC
Get(const char *Name)
{
    PKMTFUNC Func = (PKMTFUNC)GetProcAddress(D3d11, Name);

    ok(Func != NULL, "d3d11 does not export %s\n", Name);
    return Func;
}

static void
TestInertEntries(void)
{
    static const char *Names[] =
    {
        "D3DKMTCloseAdapter", "D3DKMTCreateAllocation", "D3DKMTCreateContext", "D3DKMTCreateDevice",
        "D3DKMTCreateSynchronizationObject", "D3DKMTDestroyAllocation", "D3DKMTDestroyContext", "D3DKMTDestroyDevice",
        "D3DKMTDestroySynchronizationObject", "D3DKMTGetContextSchedulingPriority", "D3DKMTGetDisplayModeList",
        "D3DKMTGetMultisampleMethodList", "D3DKMTGetRuntimeData", "D3DKMTGetSharedPrimaryHandle", "D3DKMTLock",
        "D3DKMTPresent", "D3DKMTQueryAllocationResidency", "D3DKMTRender", "D3DKMTSetAllocationPriority",
        "D3DKMTSetContextSchedulingPriority", "D3DKMTSetDisplayMode", "D3DKMTSetDisplayPrivateDriverFormat",
        "D3DKMTSetGammaRamp", "D3DKMTSetVidPnSourceOwner", "D3DKMTSignalSynchronizationObject", "D3DKMTUnlock",
        "D3DKMTWaitForSynchronizationObject", "D3DKMTWaitForVerticalBlankEvent",
    };
    BYTE Buffer[256];
    PKMTFUNC Func;
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        if (!(Func = Get(Names[i])))
            continue;
        memset(Buffer, 0xcc, sizeof(Buffer));
        ok(Func(Buffer) == STATUS_SUCCESS, "%s did not succeed\n", Names[i]);
        for (j = 0; j < sizeof(Buffer) && Buffer[j] == 0xcc; j++);
        ok(j == sizeof(Buffer), "%s wrote byte %lu\n", Names[i], j);
        ok(Func(NULL) == STATUS_SUCCESS, "%s(NULL) did not succeed\n", Names[i]);
    }

    ok(GetProcAddress(D3d11, "D3DKMTCheckVidPnExclusiveOwnership") == NULL, "d3d11 exports D3DKMTCheckVidPnExclusiveOwnership\n");
    ok(GetProcAddress(D3d11, "D3DKMTOpenAdapterFromGdiDisplayName") == NULL, "d3d11 exports D3DKMTOpenAdapterFromGdiDisplayName\n");
}

static void
TestEscape(void)
{
    PKMTFUNC Escape = Get("D3DKMTEscape");
    D3DKMT_ESCAPE Args;
    BYTE Data[4];

    if (!Escape)
        return;
    memset(&Args, 0, sizeof(Args));
    memset(Data, 0xcc, sizeof(Data));
    Args.Type = D3DKMT_ESCAPE_HISTORY_BUFFER_STATUS;
    Args.pPrivateDriverData = Data;
    Args.PrivateDriverDataSize = sizeof(Data);
    ok(Escape(&Args) == STATUS_SUCCESS, "history buffer status escape failed\n");
    ok(Data[0] == 1 && Data[1] == 0xcc, "history buffer status: %02x %02x\n", Data[0], Data[1]);

    memset(Data, 0xcc, sizeof(Data));
    Args.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    ok(Escape(&Args) == STATUS_SUCCESS, "driver private escape failed\n");
    ok(Data[0] == 0xcc, "driver private escape wrote %02x\n", Data[0]);
}

static void
TestDeviceState(void)
{
    PKMTFUNC GetState = Get("D3DKMTGetDeviceState");
    D3DKMT_GETDEVICESTATE State;
    BYTE *Union = (BYTE *)&State + FIELD_OFFSET(D3DKMT_GETDEVICESTATE, ExecutionState);
    ULONG i;

    if (!GetState)
        return;
    memset(&State, 0xcc, sizeof(State));
    State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    ok(GetState(&State) == STATUS_SUCCESS, "execution state failed\n");
    ok(State.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "execution state %u\n", State.ExecutionState);

    memset(&State, 0xcc, sizeof(State));
    State.StateType = D3DKMT_DEVICESTATE_PRESENT;
    ok(GetState(&State) == STATUS_SUCCESS, "present state failed\n");
    for (i = 0; i < 0x28 && Union[i] == 0; i++);
    ok(i == 0x28, "present state not zeroed at byte %lu\n", i);

    State.StateType = D3DKMT_DEVICESTATE_RESET;
    ok(GetState(&State) == STATUS_UNSUCCESSFUL, "reset state did not fail\n");
}

static void
TestAdapter(void)
{
    PKMTFUNC Open = Get("D3DKMTOpenAdapterFromHdc"), Query = Get("D3DKMTQueryAdapterInfo");
    PKMTFUNC OpenResource = Get("D3DKMTOpenResource"), ResourceInfo = Get("D3DKMTQueryResourceInfo");
    D3DKMT_OPENADAPTERFROMHDC First, Second;
    D3DKMT_QUERYADAPTERINFO Info;
    D3DKMT_UMDFILENAMEINFO Umd;
    UINT Caps;

    if (Open)
    {
        memset(&First, 0, sizeof(First));
        memset(&Second, 0, sizeof(Second));
        First.VidPnSourceId = Second.VidPnSourceId = 0x5a5a;
        ok(Open(&First) == STATUS_SUCCESS && Open(&Second) == STATUS_SUCCESS, "opening an adapter failed\n");
        ok(First.hAdapter == 0xf0f && Second.hAdapter == 0xf0f, "adapter handles %#x %#x\n", First.hAdapter, Second.hAdapter);
        ok(First.AdapterLuid.LowPart != Second.AdapterLuid.LowPart || First.AdapterLuid.HighPart != Second.AdapterLuid.HighPart,
           "both opens got LUID %lx:%lx\n", First.AdapterLuid.HighPart, First.AdapterLuid.LowPart);
        ok(First.VidPnSourceId == 0x5a5a, "VidPnSourceId set to %u\n", First.VidPnSourceId);
    }

    if (OpenResource && ResourceInfo)
    {
        ok(OpenResource(NULL) == STATUS_INVALID_PARAMETER, "D3DKMTOpenResource did not fail\n");
        ok(ResourceInfo(NULL) == STATUS_INVALID_PARAMETER, "D3DKMTQueryResourceInfo did not fail\n");
    }

    if (!Query)
        return;
    memset(&Info, 0, sizeof(Info));
    memset(&Umd, 0, sizeof(Umd));
    Info.Type = KMTQAITYPE_UMDRIVERNAME;
    Info.pPrivateDriverData = &Umd;
    Info.PrivateDriverDataSize = sizeof(Umd);
    Umd.Version = KMTUMDVERSION_DX9;
    ok(Query(&Info) == STATUS_UNSUCCESSFUL, "DX9 driver name did not fail\n");
    Umd.Version = KMTUMDVERSION_DX11;
    ok(Query(&Info) == STATUS_SUCCESS && Umd.UmdFileName[0], "DX11 driver name failed\n");
    trace("UMD name %ls\n", Umd.UmdFileName);

    Caps = 0xffffffff;
    Info.Type = KMTQAITYPE_CHECKDRIVERUPDATESTATUS;
    Info.pPrivateDriverData = &Caps;
    Info.PrivateDriverDataSize = sizeof(Caps);
    ok(Query(&Info) == STATUS_SUCCESS && Caps == 0, "driver update status %#x\n", Caps);

    Caps = 0xfffffff8;
    Info.Type = KMTQAITYPE_WDDM_2_0_CAPS;
    ok(Query(&Info) == STATUS_SUCCESS && Caps == 0xfffffffd, "WDDM 2.0 caps %#x\n", Caps);
    Info.PrivateDriverDataSize = 8;
    ok(Query(&Info) == STATUS_INVALID_PARAMETER, "WDDM 2.0 caps with 8 bytes did not fail\n");

    Caps = 0x12345678;
    Info.Type = KMTQAITYPE_GETSEGMENTSIZE;
    Info.PrivateDriverDataSize = sizeof(Caps);
    ok(Query(&Info) == STATUS_SUCCESS && Caps == 0x12345678, "segment size query: %#x\n", Caps);
}

START_TEST(kmt_forwards)
{
    D3d11 = LoadLibraryW(L"d3d11.dll");
    if (!D3d11)
    {
        skip("d3d11.dll is not available: %lu\n", GetLastError());
        return;
    }
    TestInertEntries();
    TestEscape();
    TestDeviceState();
    TestAdapter();
}
