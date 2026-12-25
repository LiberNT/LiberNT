/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for work submitted to a device that is marked as failed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ENTRY(Type, Name) ((Type)D3dkmtResolve(Name))

typedef struct _SUBMIT_FIXTURE
{
    D3DKMT_HANDLE Device;
    D3DKMT_HANDLE Context;
    D3DKMT_HANDLE Fence;
} SUBMIT_FIXTURE;

static NTSTATUS Submit(const SUBMIT_FIXTURE *Fixture, UINT Length)
{
    D3DKMT_SUBMITCOMMAND Request = {0};

    Request.Commands = 0x10000;
    Request.CommandLength = Length;
    Request.Flags.NullRendering = 1;
    Request.BroadcastContextCount = 1;
    Request.BroadcastContext[0] = Fixture->Context;
    return ENTRY(PFND3DKMT_SUBMITCOMMAND, "D3DKMTSubmitCommand")(&Request);
}

static NTSTATUS Signal(const SUBMIT_FIXTURE *Fixture)
{
    const UINT64 Value = 1;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU Request = {0};

    Request.hContext = Fixture->Context;
    Request.ObjectCount = 1;
    Request.ObjectHandleArray = &Fixture->Fence;
    Request.MonitoredFenceValueArray = &Value;
    return ENTRY(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU, "D3DKMTSignalSynchronizationObjectFromGpu")(&Request);
}

static NTSTATUS Wait(const SUBMIT_FIXTURE *Fixture)
{
    const UINT64 Value = 1;
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU Request = {0};

    Request.hContext = Fixture->Context;
    Request.ObjectCount = 1;
    Request.ObjectHandleArray = &Fixture->Fence;
    Request.MonitoredFenceValueArray = &Value;
    return ENTRY(PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU, "D3DKMTWaitForSynchronizationObjectFromGpu")(&Request);
}

static BOOL SetUp(D3DKMT_HANDLE Adapter, SUBMIT_FIXTURE *Fixture)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Fence = {0};
    D3DKMT_CREATECONTEXTVIRTUAL Context = {0};
    D3DKMT_CREATEDEVICE Device = {0};
    NTSTATUS Status;

    Device.hAdapter = Adapter;
    Status = D3DKMTCreateDevice(&Device);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->Device = Device.hDevice;
    Context.hDevice = Device.hDevice;
    Context.EngineAffinity = 1;
    Status = ENTRY(PFND3DKMT_CREATECONTEXTVIRTUAL, "D3DKMTCreateContextVirtual")(&Context);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateContextVirtual: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->Context = Context.hContext;
    Fence.hDevice = Device.hDevice;
    Fence.Info.Type = D3DDDI_MONITORED_FENCE;
    Status = D3DKMTCreateSynchronizationObject2(&Fence);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateSynchronizationObject2: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->Fence = Fence.hSyncObject;
    return TRUE;
}

static void TearDown(const SUBMIT_FIXTURE *Fixture)
{
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Fence = { Fixture->Fence };
    D3DKMT_DESTROYCONTEXT Context = { Fixture->Context };
    D3DKMT_DESTROYDEVICE Device = { Fixture->Device };

    if (Fixture->Fence)
        ok(D3DKMTDestroySynchronizationObject(&Fence) == STATUS_SUCCESS, "destroying the fence failed\n");
    if (Fixture->Context)
        ok(D3DKMTDestroyContext(&Context) == STATUS_SUCCESS, "destroying the context failed\n");
    if (Fixture->Device)
        ok(D3DKMTDestroyDevice(&Device) == STATUS_SUCCESS, "destroying the device failed\n");
}

static void CheckSync(const SUBMIT_FIXTURE *Fixture, const char *When)
{
    NTSTATUS Status;

    Status = Signal(Fixture);
    ok(Status == STATUS_SUCCESS, "%s device: signalling: %#lx\n", When, Status);
    Status = Wait(Fixture);
    ok(Status == STATUS_SUCCESS, "%s device: waiting: %#lx\n", When, Status);
}

static void TestReason(D3DKMT_HANDLE Adapter, ULONG Reason)
{
    static const UINT Lengths[] = { 0, sizeof(ULONG), 0x1000 };
    NTSTATUS Healthy[ARRAYSIZE(Lengths)];
    D3DKMT_MARKDEVICEASERROR Error = {0};
    SUBMIT_FIXTURE Fixture = {0};
    NTSTATUS Status;
    ULONG Index;

    if (SetUp(Adapter, &Fixture))
    {
        for (Index = 0; Index < ARRAYSIZE(Lengths); ++Index)
        {
            Healthy[Index] = Submit(&Fixture, Lengths[Index]);
            trace("%u command bytes on a healthy device: %#lx\n", Lengths[Index], Healthy[Index]);
        }
        CheckSync(&Fixture, "healthy");
        Error.hDevice = Fixture.Device;
        Error.Reason = (D3DKMT_DEVICE_ERROR_REASON)Reason;
        Status = ENTRY(PFND3DKMT_MARKDEVICEASERROR, "D3DKMTMarkDeviceAsError")(&Error);
        ok(Status == STATUS_SUCCESS, "D3DKMTMarkDeviceAsError: %#lx\n", Status);
        for (Index = 0; Index < ARRAYSIZE(Lengths); ++Index)
        {
            Status = Submit(&Fixture, Lengths[Index]);
            ok(Status == Healthy[Index], "%u command bytes on a failed device: %#lx, healthy %#lx\n",
               Lengths[Index], Status, Healthy[Index]);
        }
        CheckSync(&Fixture, "failed");
    }
    TearDown(&Fixture);
}

START_TEST(lost_device_submit)
{
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_ENUMADAPTERS2 List = {0};
    ULONG Tested = 0;
    NTSTATUS Status;
    ULONG Index;

    List.NumAdapters = ARRAYSIZE(Adapters);
    List.pAdapters = Adapters;
    Status = ENTRY(PFND3DKMT_ENUMADAPTERS2, "D3DKMTEnumAdapters2")(&List);
    ok(Status == STATUS_SUCCESS, "D3DKMTEnumAdapters2: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < List.NumAdapters; ++Index)
    {
        D3DKMT_CLOSEADAPTER Close = { Adapters[Index].hAdapter };
        D3DKMT_QUERYADAPTERINFO Query = {0};
        D3DKMT_ADAPTERTYPE Type = {0};

        Query.hAdapter = Adapters[Index].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        Status = D3DKMTQueryAdapterInfo(&Query);
        ok(Status == STATUS_SUCCESS, "D3DKMTQueryAdapterInfo: %#lx\n", Status);
        /* A hardware driver expects private data with every submission */
        if (NT_SUCCESS(Status) && Type.SoftwareDevice && Type.RenderSupported)
        {
            TestReason(Adapters[Index].hAdapter, D3DKMT_DEVICE_ERROR_REASON_GENERIC);
            TestReason(Adapters[Index].hAdapter, (ULONG)D3DKMT_DEVICE_ERROR_REASON_DRIVER_ERROR);
            ++Tested;
        }
        ok(D3DKMTCloseAdapter(&Close) == STATUS_SUCCESS, "closing the adapter failed\n");
    }
    if (!Tested)
        skip("no software adapter\n");
}
