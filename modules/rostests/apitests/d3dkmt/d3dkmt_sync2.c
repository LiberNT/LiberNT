/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WDDM 2.0 synchronization surface tests
 *              (CreateSynchronizationObject2 monitored fences, From-CPU/GPU ops)
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 *
 * WDDM 2.0 introduced the monitored fence: a 64-bit GPU/CPU-visible counter
 * (D3DDDI_MONITORED_FENCE) created via D3DKMTCreateSynchronizationObject2, which
 * can be waited on and signalled directly from the CPU (WaitFor/Signal...FromCpu)
 * and from the GPU (Signal...FromGpu). They are the backbone of WDDM 2.x
 * scheduling and paging-queue completion.
 *
 * Reference: Microsoft "D3DKMTCreateSynchronizationObject2",
 *            "D3DKMTWaitForSynchronizationObjectFromCpu",
 *            "D3DKMTSignalSynchronizationObjectFromCpu/FromGpu", "Monitored fences".
 *
 * Creating a monitored fence needs a render device, so the positive path is
 * exercised on a render-capable adapter and skipped otherwise; the portable
 * contract (NULL refused) is always validated.
 */

#include "precomp.h"

/* ---- NULL-argument contract across the WDDM2 sync surface ---- */
static void Test_CreateSyncObject2_NullArg(void)
{
    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, p, "D3DKMTCreateSynchronizationObject2");
    EXPECT_NULL_REJECTED(p, "D3DKMTCreateSynchronizationObject2");
}

static void Test_WaitForSyncObject2_NullArg(void)
{
    LOADFN(PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECT2, p, "D3DKMTWaitForSynchronizationObject2");
    EXPECT_NULL_REJECTED(p, "D3DKMTWaitForSynchronizationObject2");
}

static void Test_SignalSyncObject2_NullArg(void)
{
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2, p, "D3DKMTSignalSynchronizationObject2");
    EXPECT_NULL_REJECTED(p, "D3DKMTSignalSynchronizationObject2");
}

static void Test_WaitForSyncObjectFromCpu_NullArg(void)
{
    LOADFN(PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU, p,
           "D3DKMTWaitForSynchronizationObjectFromCpu");
    EXPECT_NULL_REJECTED(p, "D3DKMTWaitForSynchronizationObjectFromCpu");
}

static void Test_SignalSyncObjectFromCpu_NullArg(void)
{
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU, p,
           "D3DKMTSignalSynchronizationObjectFromCpu");
    EXPECT_NULL_REJECTED(p, "D3DKMTSignalSynchronizationObjectFromCpu");
}

static void Test_SignalSyncObjectFromGpu_NullArg(void)
{
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU, p,
           "D3DKMTSignalSynchronizationObjectFromGpu");
    EXPECT_NULL_REJECTED(p, "D3DKMTSignalSynchronizationObjectFromGpu");
}

/* ---- Monitored fence create on a real device (skip on display-only) ---- */
static void Test_CreateSyncObject2_ReservedFlags(void)
{
    D3DKMT_HANDLE hAdapter, hDevice;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 cso;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, pCreate,
           "D3DKMTCreateSynchronizationObject2");

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter) { skip("No adapter on \\\\.\\DISPLAY1\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice) { skip("CreateDevice failed\n"); CloseAdapter(hAdapter); return; }

    memset(&cso, 0, sizeof(cso));
    cso.hDevice = hDevice;
    cso.Info.Type = D3DDDI_MONITORED_FENCE;
    cso.Info.Flags.Value = 0x800;
    Status = pCreate(&cso);
    ok(Status == STATUS_INVALID_PARAMETER, "Reserved flag 0x800 returned 0x%08lX\n", (long)Status);

    cso.Info.Flags.Value = 0x40000000;
    Status = pCreate(&cso);
    ok(Status == STATUS_INVALID_PARAMETER, "Reserved flag 0x40000000 returned 0x%08lX\n", (long)Status);

    cso.Info.Type = (D3DDDI_SYNCHRONIZATIONOBJECT_TYPE)0x7F;
    cso.Info.Flags.Value = 0x800;
    Status = pCreate(&cso);
    ok(Status == STATUS_INVALID_PARAMETER, "Reserved flag with an unknown type returned 0x%08lX\n", (long)Status);

    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
}

static void Test_MonitoredFence_Lifecycle(void)
{
    D3DKMT_HANDLE hAdapter, hDevice;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 cso;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, pCreate,
           "D3DKMTCreateSynchronizationObject2");
    LOAD_D3DKMT(D3DKMTDestroySynchronizationObject);

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter) { skip("No adapter on \\\\.\\DISPLAY1\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice) { skip("CreateDevice failed\n"); CloseAdapter(hAdapter); return; }

    memset(&cso, 0, sizeof(cso));
    cso.hDevice = hDevice;
    cso.Info.Type = D3DDDI_MONITORED_FENCE;
    cso.Info.MonitoredFence.InitialFenceValue = 0;

    Status = pCreate(&cso);
    if (!NT_SUCCESS(Status))
    {
        skip("Monitored fence create not supported on this device (0x%08lX)\n",
             (long)Status);
        goto cleanup;
    }

    ok(cso.hSyncObject != 0, "Monitored fence handle should be non-zero\n");

    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT dso;
        memset(&dso, 0, sizeof(dso));
        dso.hSyncObject = cso.hSyncObject;
        Status = pfnD3DKMTDestroySynchronizationObject(&dso);
        ok_succeeded(Status,
           "DestroySynchronizationObject(monitored fence) failed 0x%08lX\n", (long)Status);
    }

cleanup:
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
}

/*
 * The documented WDDM2 monitored-fence contract: creation returns a
 * read-only CPU mapping of the 64-bit fence value seeded with
 * InitialFenceValue, and CPU-side signals update it.  These assertions
 * hold identically on Win11.
 */
static void Test_MonitoredFence_CpuValuePage(void)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 cso;
    D3DKMT_HANDLE hAdapter, hDevice;
    NTSTATUS Status;
    volatile const UINT64 *FenceVa;
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pSignal;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pWait;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)
              LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pSignal = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)
              LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    pWait   = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)
              LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)
               LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    if (!pCreate || !pSignal || !pWait || !pDestroy)
    {
        skip("monitored-fence entry points not exported\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter) { skip("No adapter on \\\\.\\DISPLAY1\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice) { skip("CreateDevice failed\n"); CloseAdapter(hAdapter); return; }

    memset(&cso, 0, sizeof(cso));
    cso.hDevice = hDevice;
    cso.Info.Type = D3DDDI_MONITORED_FENCE;
    cso.Info.MonitoredFence.InitialFenceValue = 7;

    Status = pCreate(&cso);
    if (!NT_SUCCESS(Status))
    {
        skip("Monitored fence create not supported (0x%08lX)\n", (long)Status);
        goto cleanup;
    }

    FenceVa = (volatile const UINT64 *)
              cso.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    ok(FenceVa != NULL, "FenceValueCPUVirtualAddress should be non-NULL\n");

    if (FenceVa != NULL)
    {
        ok(*FenceVa == 7,
           "mapped fence value should equal InitialFenceValue (7), got %I64u\n",
           *FenceVa);

        {
            D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU sig;
            D3DKMT_HANDLE Handles[1];
            UINT64 Values[1];

            memset(&sig, 0, sizeof(sig));
            Handles[0] = cso.hSyncObject;
            Values[0] = 42;
            sig.hDevice = hDevice;
            sig.ObjectCount = 1;
            sig.ObjectHandleArray = Handles;
            sig.FenceValueArray = Values;

            Status = pSignal(&sig);
            ok_succeeded(Status,
               "SignalSynchronizationObjectFromCpu failed 0x%08lX\n",
               (long)Status);

            if (NT_SUCCESS(Status))
            {
                ok(*FenceVa == 42,
                   "mapped fence value should be 42 after CPU signal, "
                   "got %I64u\n", *FenceVa);
            }

            /* A satisfied wait must complete immediately. */
            {
                D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU wait;

                memset(&wait, 0, sizeof(wait));
                wait.hDevice = hDevice;
                wait.ObjectCount = 1;
                wait.ObjectHandleArray = Handles;
                wait.FenceValueArray = Values;

                Status = pWait(&wait);
                ok_succeeded(Status,
                   "WaitForSynchronizationObjectFromCpu(42) failed "
                   "0x%08lX\n", (long)Status);

                /* Only WaitAny is defined; the other flag bits are reserved. */
                wait.Flags.Value = 2;
                Status = pWait(&wait);
                ok(Status == STATUS_INVALID_PARAMETER,
                   "WaitForSynchronizationObjectFromCpu with a reserved flag returned 0x%08lX\n", (long)Status);
            }
        }
    }

    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT dso;
        memset(&dso, 0, sizeof(dso));
        dso.hSyncObject = cso.hSyncObject;
        Status = pDestroy(&dso);
        ok_succeeded(Status,
           "DestroySynchronizationObject failed 0x%08lX\n", (long)Status);
    }

cleanup:
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
}

static NTSTATUS D3dkmtTestSignalFromCpu(_In_ PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Signal, _In_ D3DKMT_HANDLE Device, _In_reads_(Count) const D3DKMT_HANDLE *Handles, _In_reads_(Count) const UINT64 *FenceValues, _In_ UINT Count, _In_ BOOL AllowFenceRewind)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Arguments;

    memset(&Arguments, 0, sizeof(Arguments));
    Arguments.hDevice = Device;
    Arguments.ObjectCount = Count;
    Arguments.ObjectHandleArray = Handles;
    Arguments.FenceValueArray = FenceValues;
    Arguments.Flags.AllowFenceRewind = AllowFenceRewind != FALSE;
    return Signal(&Arguments);
}

static NTSTATUS D3dkmtTestWaitFromCpu(_In_ PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Wait, _In_ D3DKMT_HANDLE Device, _In_reads_(Count) const D3DKMT_HANDLE *Handles, _In_reads_(Count) const UINT64 *FenceValues, _In_ UINT Count, _In_opt_ HANDLE Event, _In_ BOOL WaitAny)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Arguments;

    memset(&Arguments, 0, sizeof(Arguments));
    Arguments.hDevice = Device;
    Arguments.ObjectCount = Count;
    Arguments.ObjectHandleArray = Handles;
    Arguments.FenceValueArray = FenceValues;
    Arguments.hAsyncEvent = Event;
    Arguments.Flags.WaitAny = WaitAny != FALSE;
    return Wait(&Arguments);
}

static void D3dkmtTestDestroySyncObject(_In_ PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy, _In_ D3DKMT_HANDLE Handle)
{
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Arguments;
    NTSTATUS Status;

    if (Handle == 0)
        return;
    memset(&Arguments, 0, sizeof(Arguments));
    Arguments.hSyncObject = Handle;
    Status = Destroy(&Arguments);
    ok_succeeded(Status, "DestroySynchronizationObject(0x%08lX) failed 0x%08lX\n", (unsigned long)Handle, (long)Status);
}

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_0)
static BOOL
D3dkmtTestIsSoftGpuAdapter(
    _In_ PFND3DKMT_QUERYADAPTERINFO QueryAdapterInfo,
    _In_ D3DKMT_HANDLE hAdapter)
{
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_UMDFILENAMEINFO Name;
    const WCHAR *Base;
    const WCHAR *Cursor;

    memset(&Name, 0, sizeof(Name));
    Name.Version = KMTUMDVERSION_DX11;
    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Name;
    Query.PrivateDriverDataSize = sizeof(Name);
    if (!NT_SUCCESS(QueryAdapterInfo(&Query)) ||
        Name.UmdFileName[0] == UNICODE_NULL)
    {
        return FALSE;
    }

    Base = Name.UmdFileName;
    for (Cursor = Name.UmdFileName;
         *Cursor != UNICODE_NULL;
         ++Cursor)
    {
        if (*Cursor == L'\\' || *Cursor == L'/')
            Base = Cursor + 1;
    }
    return lstrcmpiW(Base, L"softgpud3d.dll") == 0;
}

static void
EscapeCpuEventUsage(PFN_D3DKMTEscape pEscape, D3DKMT_HANDLE hAdapter, D3DKMT_HANDLE hDevice,
                    D3DKMT_HANDLE hSyncObject, NTSTATUS *Status, UINT64 *Cookie)
{
    D3DDDI_DRIVERESCAPE_CPUEVENTUSAGE Usage;
    D3DKMT_ESCAPE Escape;

    memset(&Usage, 0, sizeof(Usage));
    Usage.EscapeType = D3DDDI_DRIVERESCAPETYPE_CPUEVENTUSAGE;
    Usage.hSyncObject = hSyncObject;
    Usage.Usage[0] = 1;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = hAdapter;
    Escape.hDevice = hDevice;
    Escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    Escape.Flags.DriverKnownEscape = 1;
    Escape.Flags.NoAdapterSynchronization = 1;
    Escape.pPrivateDriverData = &Usage;
    Escape.PrivateDriverDataSize = sizeof(Usage);
    *Status = pEscape(&Escape);
    *Cookie = Usage.hKmdCpuEvent;
}

static void
Test_KmdCpuEvent_OtherDevice(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate, PFN_D3DKMTEscape pEscape,
                             D3DKMT_HANDLE hAdapter, D3DKMT_HANDLE hDevice, HANDLE Event)
{
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create = {0};
    D3DKMT_HANDLE hOther;
    NTSTATUS Status;
    UINT64 Cookie;

    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    hOther = CreateTestDevice(hAdapter);
    ok(hOther != 0, "second CreateDevice failed\n");
    if (hOther == 0 || pDestroy == NULL)
        return;

    Create.hDevice = hOther;
    Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Create.Info.Flags.SignalByKmd = 1;
    Create.Info.CPUNotification.Event = Event;
    Status = pCreate(&Create);
    ok_succeeded(Status, "SignalByKmd creation on a second device failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        EscapeCpuEventUsage(pEscape, hAdapter, hDevice, Create.hSyncObject, &Status, &Cookie);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok(Cookie == 0, "escape through the wrong device wrote cookie %I64x\n", Cookie);

        EscapeCpuEventUsage(pEscape, hAdapter, 0, Create.hSyncObject, &Status, &Cookie);
        ok_succeeded(Status, "escape without a device handle on the second device's CPU event failed 0x%08lX\n", (long)Status);
        ok(Cookie == 0, "escape without a device handle on the second device leaked cookie %I64x\n", Cookie);

        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    }
    DestroyTestDevice(hOther);
}

static void
Test_KmdCpuEvent_NotSignalByKmd(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate, PFN_D3DKMTEscape pEscape,
                                D3DKMT_HANDLE hAdapter, D3DKMT_HANDLE hDevice, HANDLE Event)
{
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create = {0};
    NTSTATUS Status;
    UINT64 Cookie;

    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    if (pDestroy == NULL)
        return;
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Create.Info.CPUNotification.Event = Event;
    Status = pCreate(&Create);
    ok_succeeded(Status, "CPU notification creation without SignalByKmd failed 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        return;

    EscapeCpuEventUsage(pEscape, hAdapter, 0, Create.hSyncObject, &Status, &Cookie);
    ok_failed(Status, "escape without a device handle accepted a CPU event the driver does not signal\n");
    ok(Cookie == 0, "escape on a CPU event the driver does not signal wrote cookie %I64x\n", Cookie);
    D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
}

static void
Test_KmdCpuEvent_LifecycleAndKnownEscape(void)
{
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    PFND3DKMT_QUERYADAPTERINFO pQuery;
    PFN_D3DKMTEscape pEscape;
    D3DDDI_DRIVERESCAPE_CPUEVENTUSAGE Usage;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create = {0};
    D3DKMT_ESCAPE Escape;
    D3DKMT_HANDLE hAdapter = 0;
    D3DKMT_HANDLE hDevice = 0;
    HANDLE Event = NULL;
    NTSTATUS Status;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)
              LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)
               LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pQuery = (PFND3DKMT_QUERYADAPTERINFO)
             LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    pEscape = (PFN_D3DKMTEscape)LoadD3DKMTProc("D3DKMTEscape");
    if (pCreate == NULL || pDestroy == NULL ||
        pQuery == NULL || pEscape == NULL)
    {
        skip("WDDM CPU-event lifecycle entry points unavailable\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    if (!D3dkmtTestIsSoftGpuAdapter(pQuery, hAdapter))
    {
        skip("adapter does not use the softgpu CPU-event contract\n");
        goto Cleanup;
    }

    hDevice = CreateTestDevice(hAdapter);
    if (hDevice == 0)
    {
        skip("CreateDevice failed\n");
        goto Cleanup;
    }
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Create.Info.Flags.SignalByKmd = 1;
    Create.Info.CPUNotification.Event = Event;
    Status = pCreate(&Create);
    /* SignalByKmd is a WDDM 3.0 contract. An OS built to a lower
     * compatibility ceiling refuses it, which is correct for that ceiling. */
    if (Status == STATUS_NOT_SUPPORTED)
    {
        skip("SignalByKmd not supported at this WDDM level\n");
        goto Cleanup;
    }
    ok_succeeded(Status,
                 "CreateSynchronizationObject2(SignalByKmd) failed "
                 "0x%08lX\n",
                 (long)Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    ok(Create.hSyncObject != 0,
       "SignalByKmd creation returned a zero sync handle\n");

    /*
     * The OS substitutes the private KMD cookie only for the DDI call.  It
     * must never copy that kernel pointer back to UMD.
     */
    memset(&Usage, 0, sizeof(Usage));
    Usage.EscapeType = D3DDDI_DRIVERESCAPETYPE_CPUEVENTUSAGE;
    Usage.hSyncObject = Create.hSyncObject;
    Usage.Usage[0] = 1;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = hAdapter;
    Escape.hDevice = hDevice;
    Escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    Escape.Flags.DriverKnownEscape = 1;
    Escape.Flags.NoAdapterSynchronization = 1;
    Escape.pPrivateDriverData = &Usage;
    Escape.PrivateDriverDataSize = sizeof(Usage);
    Status = pEscape(&Escape);
    ok_succeeded(Status,
                 "CPUEVENTUSAGE known escape failed 0x%08lX\n",
                 (long)Status);
    ok(Usage.hKmdCpuEvent == 0,
       "known escape leaked KMD CPU-event cookie %I64x\n",
       Usage.hKmdCpuEvent);

    Escape.hDevice = 0;
    Status = pEscape(&Escape);
    ok_succeeded(Status,
                 "CPUEVENTUSAGE known escape without a device handle failed 0x%08lX\n",
                 (long)Status);
    ok(Usage.hKmdCpuEvent == 0,
       "known escape without a device handle leaked KMD CPU-event cookie %I64x\n",
       Usage.hKmdCpuEvent);

    Usage.hKmdCpuEvent = 0x1122334455667788ULL;
    Status = pEscape(&Escape);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(Usage.hKmdCpuEvent == 0x1122334455667788ULL,
       "refused escape without a device handle rewrote caller cookie to %I64x\n",
       Usage.hKmdCpuEvent);
    Usage.hKmdCpuEvent = 0;

    Escape.hContext = 0x40000040;
    Status = pEscape(&Escape);
    ok_failed(Status, "known escape without a device handle accepted a context handle\n");
    ok(Usage.hKmdCpuEvent == 0,
       "refused escape with a context handle wrote cookie %I64x\n",
       Usage.hKmdCpuEvent);
    Escape.hContext = 0;
    Escape.hDevice = hDevice;

    Test_KmdCpuEvent_OtherDevice(pCreate, pEscape, hAdapter, hDevice, Event);
    Test_KmdCpuEvent_NotSignalByKmd(pCreate, pEscape, hAdapter, hDevice, Event);

    Usage.hKmdCpuEvent = 0x1122334455667788ULL;
    Status = pEscape(&Escape);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(Usage.hKmdCpuEvent == 0x1122334455667788ULL,
       "refused escape rewrote caller cookie to %I64x\n",
       Usage.hKmdCpuEvent);
    Usage.hKmdCpuEvent = 0;

    D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    Create.hSyncObject = 0;

    Status = pEscape(&Escape);
    ok_failed(Status, "known escape accepted a destroyed CPU event\n");
    Escape.hDevice = 0;
    Status = pEscape(&Escape);
    ok_failed(Status, "known escape without a device handle accepted a destroyed CPU event\n");
    ok(Usage.hKmdCpuEvent == 0,
       "escape on a destroyed CPU event wrote cookie %I64x\n",
       Usage.hKmdCpuEvent);
    Escape.hDevice = hDevice;

    /*
     * The device cleanup path owns the same exactly-once DestroyCpuEvent
     * contract when UMD leaks the public synchronization handle.
     */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Create.Info.Flags.SignalByKmd = 1;
    Create.Info.CPUNotification.Event = Event;
    Status = pCreate(&Create);
    ok_succeeded(Status,
                 "second SignalByKmd creation failed 0x%08lX\n",
                 (long)Status);
    if (NT_SUCCESS(Status))
    {
        DestroyTestDevice(hDevice);
        hDevice = 0;
        Create.hSyncObject = 0;
    }

Cleanup:
    if (Create.hSyncObject != 0)
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    if (Event != NULL)
        CloseHandle(Event);
    if (hDevice != 0)
        DestroyTestDevice(hDevice);
    if (hAdapter != 0)
        CloseAdapter(hAdapter);
}

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_2)
static void
Test_KmdCpuEvent_FeatureNegotiation(void)
{
    PFND3DKMT_ISFEATUREENABLED pIsFeatureEnabled;
    PFND3DKMT_QUERYADAPTERINFO pQuery;
    D3DKMT_ISFEATUREENABLED Query;
    D3DKMT_HANDLE hAdapter;
    NTSTATUS Status;

    pIsFeatureEnabled = (PFND3DKMT_ISFEATUREENABLED)
        LoadD3DKMTProc("D3DKMTIsFeatureEnabled");
    pQuery = (PFND3DKMT_QUERYADAPTERINFO)
        LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    if (pIsFeatureEnabled == NULL || pQuery == NULL)
    {
        skip("WDDM 3.2 feature-query entry points unavailable\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    if (!D3dkmtTestIsSoftGpuAdapter(pQuery, hAdapter))
    {
        skip("adapter does not use the softgpu feature contract\n");
        CloseAdapter(hAdapter);
        return;
    }

    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.FeatureId = DXGK_FEATURE_KMD_SIGNAL_CPU_EVENT;
    Status = pIsFeatureEnabled(&Query);
    ok_succeeded(Status,
                 "KMD CPU-event feature query failed 0x%08lX\n",
                 (long)Status);
    if (NT_SUCCESS(Status))
    {
        /*
         * SupportedOnCurrentConfig is published only after SoftGPU has
         * completed its KMD-to-port DxgkServicesFeature negotiation. Thus
         * 0xF validates both directions of the WDDM 3.2 handshake.
         */
        ok_eq_ulong(Query.Result.Version, 1);
        ok_eq_ulong(Query.Result.Value, 0x000f);
    }

    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.FeatureId = DXGK_FEATURE_NATIVE_FENCE;
    Status = pIsFeatureEnabled(&Query);
    ok_succeeded(Status,
                 "native-fence feature query failed 0x%08lX\n",
                 (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Query.Result.Version, 0);
        ok_eq_ulong(Query.Result.Value, 0x0002);
    }

    memset(&Query, 0, sizeof(Query));
    Query.FeatureId = DXGK_FEATURE_GPUVAIOMMU;
    Status = pIsFeatureEnabled(&Query);
    ok_succeeded(Status,
                 "global GPUVAIOMMU feature query failed 0x%08lX\n",
                 (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Query.Result.Version, 0);
        ok_eq_ulong(Query.Result.Value, 0x0002);
    }

    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.FeatureId = DXGK_FEATURE_GPUVAIOMMU;
    Status = pIsFeatureEnabled(&Query);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    memset(&Query, 0, sizeof(Query));
    Query.FeatureId = DXGK_FEATURE_KMD_SIGNAL_CPU_EVENT;
    Status = pIsFeatureEnabled(&Query);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.FeatureId = (DXGK_FEATURE_ID)0x7fffffff;
    Status = pIsFeatureEnabled(&Query);
    ok_succeeded(Status,
                 "unknown feature query failed 0x%08lX\n",
                 (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Query.Result.Version, 0);
        ok_eq_ulong(Query.Result.Value, 0);
    }

    CloseAdapter(hAdapter);
}
#endif
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
static void
D3dkmtTestSignal2CpuNotification(
    _In_ D3DKMT_HANDLE Device,
    _In_ D3DKMT_HANDLE Context,
    _In_ PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create,
    _In_ PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy,
    _In_ PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 Signal)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Sync;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 Notify;
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    NTSTATUS Status;

    ok(Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (Event == NULL)
        return;
    memset(&Sync, 0, sizeof(Sync));
    Sync.hDevice = Device;
    Sync.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Sync.Info.CPUNotification.Event = Event;
    Status = Create(&Sync);
    ok_succeeded(Status, "Create CPU notification: 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        memset(&Notify, 0, sizeof(Notify));
        Notify.hContext = Context;
        Notify.ObjectCount = 1;
        Notify.ObjectHandleArray[0] = Sync.hSyncObject;
        Notify.Fence.FenceValue = 1;
        Status = Signal(&Notify);
        ok_succeeded(Status, "Signal2 of a CPU notification with a fence value: 0x%08lX\n", (long)Status);
        if (NT_SUCCESS(Status))
            ok(WaitForSingleObject(Event, 5000) == WAIT_OBJECT_0, "Signal2 did not signal the CPU notification\n");
        D3dkmtTestDestroySyncObject(Destroy, Sync.hSyncObject);
    }
    CloseHandle(Event);
}

static void
D3dkmtTestSignal2Semaphore(
    _In_ D3DKMT_HANDLE Device,
    _In_ D3DKMT_HANDLE Context,
    _In_ PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create,
    _In_ PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy,
    _In_ PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 Signal)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Sync;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 Notify;
    NTSTATUS Status;

    memset(&Sync, 0, sizeof(Sync));
    Sync.hDevice = Device;
    Sync.Info.Type = D3DDDI_SEMAPHORE;
    Sync.Info.Semaphore.MaxCount = 2;
    Sync.Info.Semaphore.InitialCount = 0;
    Status = Create(&Sync);
    ok_succeeded(Status, "Create semaphore: 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        return;
    memset(&Notify, 0, sizeof(Notify));
    Notify.hContext = Context;
    Notify.ObjectCount = 1;
    Notify.ObjectHandleArray[0] = Sync.hSyncObject;
    Notify.Fence.FenceValue = 1;
    Status = Signal(&Notify);
    ok_succeeded(Status, "Signal2 of a semaphore with a fence value: 0x%08lX\n", (long)Status);
    D3dkmtTestDestroySyncObject(Destroy, Sync.hSyncObject);
}
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
static NTSTATUS
D3dkmtTestGpuFence(
    _In_ BOOL SignalIt,
    _In_ D3DKMT_HANDLE Context,
    _In_ D3DKMT_HANDLE Object,
    _In_ UINT64 Value,
    _In_ PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 Signal,
    _In_ PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECT2 Wait)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 SignalArgs;
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECT2 WaitArgs;

    if (SignalIt)
    {
        memset(&SignalArgs, 0, sizeof(SignalArgs));
        SignalArgs.hContext = Context;
        SignalArgs.ObjectCount = 1;
        SignalArgs.ObjectHandleArray[0] = Object;
        SignalArgs.Fence.FenceValue = Value;
        return Signal(&SignalArgs);
    }
    memset(&WaitArgs, 0, sizeof(WaitArgs));
    WaitArgs.hContext = Context;
    WaitArgs.ObjectCount = 1;
    WaitArgs.ObjectHandleArray[0] = Object;
    WaitArgs.Fence.FenceValue = Value;
    return Wait(&WaitArgs);
}
#endif

/* A GPU wait on a fence may not come before the signal it waits for, and a monitored fence is not waited on this way. */
static void Test_WaitSyncObject2_FenceBeforeSignal(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    D3DKMT_CREATECONTEXTVIRTUAL Context;
    D3DKMT_DESTROYCONTEXT DestroyContext;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Sync;
    D3DKMT_HANDLE hAdapter, hDevice;
    UINT64 Value;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATECONTEXTVIRTUAL, pCreateContext, "D3DKMTCreateContextVirtual");
    LOADFN(PFND3DKMT_DESTROYCONTEXT, pDestroyContext, "D3DKMTDestroyContext");
    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, pCreate, "D3DKMTCreateSynchronizationObject2");
    LOADFN(PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT, pDestroy, "D3DKMTDestroySynchronizationObject");
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2, pSignal, "D3DKMTSignalSynchronizationObject2");
    LOADFN(PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECT2, pWait, "D3DKMTWaitForSynchronizationObject2");
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU, pSignalCpu, "D3DKMTSignalSynchronizationObjectFromCpu");

    hAdapter = OpenRenderAdapter();
    if (!hAdapter) { skip("No render adapter\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice)
    {
        skip("CreateDevice failed on the render adapter\n");
        CloseAdapter(hAdapter);
        return;
    }
    memset(&Context, 0, sizeof(Context));
    Context.hDevice = hDevice;
    Context.EngineAffinity = 1;
    Context.Flags.NullRendering = 1;
    Status = pCreateContext(&Context);
    if (!NT_SUCCESS(Status))
    {
        skip("CreateContextVirtual refused 0x%08lX\n", (long)Status);
        DestroyTestDevice(hDevice);
        CloseAdapter(hAdapter);
        return;
    }

    memset(&Sync, 0, sizeof(Sync));
    Sync.hDevice = hDevice;
    Sync.Info.Type = D3DDDI_FENCE;
    Status = pCreate(&Sync);
    ok_succeeded(Status, "Create fence: 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Status = D3dkmtTestGpuFence(FALSE, Context.hContext, Sync.hSyncObject, 1, pSignal, pWait);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        Status = D3dkmtTestGpuFence(TRUE, Context.hContext, Sync.hSyncObject, 1, pSignal, pWait);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = D3dkmtTestGpuFence(FALSE, Context.hContext, Sync.hSyncObject, 1, pSignal, pWait);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = D3dkmtTestGpuFence(FALSE, Context.hContext, Sync.hSyncObject, 2, pSignal, pWait);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        D3dkmtTestDestroySyncObject(pDestroy, Sync.hSyncObject);
    }

    memset(&Sync, 0, sizeof(Sync));
    Sync.hDevice = hDevice;
    Sync.Info.Type = D3DDDI_MONITORED_FENCE;
    Status = pCreate(&Sync);
    ok_succeeded(Status, "Create monitored fence: 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Status = D3dkmtTestGpuFence(FALSE, Context.hContext, Sync.hSyncObject, 5, pSignal, pWait);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        Value = 5;
        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Sync.hSyncObject, &Value, 1, FALSE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        D3dkmtTestDestroySyncObject(pDestroy, Sync.hSyncObject);
    }

    memset(&DestroyContext, 0, sizeof(DestroyContext));
    DestroyContext.hContext = Context.hContext;
    ok_succeeded(pDestroyContext(&DestroyContext), "DestroyContext failed\n");
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("WDDM 2.0 contexts are not in this build\n");
#endif
}

static void Test_SignalSyncObject2_FenceValueWithoutFence(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    D3DKMT_CREATECONTEXTVIRTUAL Context;
    D3DKMT_DESTROYCONTEXT DestroyContext;
    D3DKMT_HANDLE hAdapter, hDevice;
    NTSTATUS Status;

    LOADFN(PFND3DKMT_CREATECONTEXTVIRTUAL, pCreateContext, "D3DKMTCreateContextVirtual");
    LOADFN(PFND3DKMT_DESTROYCONTEXT, pDestroyContext, "D3DKMTDestroyContext");
    LOADFN(PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2, pCreate, "D3DKMTCreateSynchronizationObject2");
    LOADFN(PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT, pDestroy, "D3DKMTDestroySynchronizationObject");
    LOADFN(PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECT2, pSignal, "D3DKMTSignalSynchronizationObject2");

    hAdapter = OpenRenderAdapter();
    if (!hAdapter) { skip("No render adapter\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice)
    {
        skip("CreateDevice failed on the render adapter\n");
        CloseAdapter(hAdapter);
        return;
    }
    memset(&Context, 0, sizeof(Context));
    Context.hDevice = hDevice;
    Context.EngineAffinity = 1;
    Context.Flags.NullRendering = 1;
    Status = pCreateContext(&Context);
    if (NT_SUCCESS(Status))
    {
        D3dkmtTestSignal2CpuNotification(hDevice, Context.hContext, pCreate, pDestroy, pSignal);
        D3dkmtTestSignal2Semaphore(hDevice, Context.hContext, pCreate, pDestroy, pSignal);
        memset(&DestroyContext, 0, sizeof(DestroyContext));
        DestroyContext.hContext = Context.hContext;
        ok_succeeded(pDestroyContext(&DestroyContext), "DestroyContext failed\n");
    }
    else
    {
        skip("CreateContextVirtual refused 0x%08lX\n", (long)Status);
    }
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("Virtual contexts need WDDM 2.0 headers\n");
#endif
}

static void Test_CreateSyncObject2_NormalizedState(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hDevice;
    HANDLE Event = NULL;
    HANDLE RestrictedEvent = NULL;
    NTSTATUS Status;

    if (pCreate == NULL || pDestroy == NULL)
    {
        skip("CreateSynchronizationObject2 lifecycle entry points unavailable\n");
        return;
    }
    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    hDevice = CreateTestDevice(hAdapter);
    if (hDevice == 0)
    {
        skip("CreateDevice failed\n");
        CloseAdapter(hAdapter);
        return;
    }

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_FENCE;
    Create.Info.Fence.FenceValue = 0x100000002ULL;
    Status = pCreate(&Create);
    ok_succeeded(Status, "CreateSynchronizationObject2(fence) failed 0x%08lX\n", (long)Status);
    D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    /* MaxCount 0 is accepted on Windows 11: the semaphore count range is not
     * validated at create time. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_SEMAPHORE;
    Create.Info.Semaphore.MaxCount = 0;
    Status = pCreate(&Create);
    ok_succeeded(Status, "CreateSynchronizationObject2(semaphore, MaxCount 0) failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    /* An initial count above the maximum is nonsense whichever way the runtime
     * words the refusal, so only "did not succeed" is the portable contract. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_SEMAPHORE;
    Create.Info.Semaphore.MaxCount = 2;
    Create.Info.Semaphore.InitialCount = 3;
    Status = pCreate(&Create);
    ok(!NT_SUCCESS(Status),
       "CreateSynchronizationObject2(semaphore, InitialCount 3 > MaxCount 2) returned 0x%08lX, expected a refusal\n",
       (long)Status);
    if (NT_SUCCESS(Status))
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
    Status = pCreate(&Create);
    /* A CPU notification object with no event: Windows 11 names the offending
     * field rather than the call, and answers STATUS_INVALID_HANDLE. */
    ok_eq_hex(Status, STATUS_INVALID_HANDLE);

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (Event != NULL)
    {
        memset(&Create, 0, sizeof(Create));
        Create.hDevice = hDevice;
        Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
        Create.Info.CPUNotification.Event = Event;
        Status = pCreate(&Create);
        ok_succeeded(Status, "CreateSynchronizationObject2(CPU_NOTIFICATION) failed 0x%08lX\n", (long)Status);
        CloseHandle(Event);
        Event = NULL;
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    }

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Event != NULL && DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &RestrictedEvent, SYNCHRONIZE, FALSE, 0))
    {
        memset(&Create, 0, sizeof(Create));
        Create.hDevice = hDevice;
        Create.Info.Type = D3DDDI_CPU_NOTIFICATION;
        Create.Info.CPUNotification.Event = RestrictedEvent;
        Status = pCreate(&Create);
        ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    }
    if (RestrictedEvent != NULL)
        CloseHandle(RestrictedEvent);
    if (Event != NULL)
        CloseHandle(Event);
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("CreateSynchronizationObject2 needs WDDM 2.0 headers\n");
#endif
}

static void Test_MonitoredFence_AccessFlags(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pSignal;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pWait;
    PFND3DKMT_QUERYADAPTERINFO pQuery;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_DRIVERVERSION DriverVersion = (D3DKMT_DRIVERVERSION)0;
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE Handle;
    volatile const UINT64 *FencePage;
    HANDLE Event;
    UINT64 Value;
    NTSTATUS Status;
    BOOL DriverVersionKnown = FALSE;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pSignal = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    pWait = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pQuery = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    if (!pCreate || !pDestroy || !pSignal || !pWait)
    {
        skip("monitored-fence access-flag entry points not exported\n");
        return;
    }
    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0) { skip("No adapter on \\\\.\\DISPLAY1\n"); return; }
    hDevice = CreateTestDevice(hAdapter);
    if (hDevice == 0) { skip("CreateDevice failed\n"); CloseAdapter(hAdapter); return; }
    if (pQuery != NULL)
    {
        memset(&Query, 0, sizeof(Query));
        Query.hAdapter = hAdapter;
        Query.Type = KMTQAITYPE_DRIVERVERSION;
        Query.pPrivateDriverData = &DriverVersion;
        Query.PrivateDriverDataSize = sizeof(DriverVersion);
        DriverVersionKnown = NT_SUCCESS(pQuery(&Query));
    }

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.MonitoredFence.InitialFenceValue = 11;
    Create.Info.MonitoredFence.EngineAffinity = 1;
    Create.Info.SharedHandle = (D3DKMT_HANDLE)0xBAD0F003;
    Status = pCreate(&Create);
    if (!NT_SUCCESS(Status))
    {
        skip("NoGPUAccess monitored fence create refused 0x%08lX\n", (long)Status);
        goto Cleanup;
    }
    Handle = Create.hSyncObject;
    FencePage = (volatile const UINT64 *)Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    ok(FencePage != NULL, "NoGPUAccess fence must retain its CPU mapping\n");
    ok(Create.Info.MonitoredFence.FenceValueGPUVirtualAddress == 0, "NoGPUAccess fence received GPU VA %I64x\n", Create.Info.MonitoredFence.FenceValueGPUVirtualAddress);
    /* Windows 11 leaves SharedHandle alone for an unshared fence rather than
     * zeroing it; what must never happen is a fabricated shared handle. */
    ok(Create.Info.SharedHandle == 0 || Create.Info.SharedHandle == (D3DKMT_HANDLE)0xBAD0F003,
       "unshared monitored fence produced SharedHandle 0x%08lX\n", (unsigned long)Create.Info.SharedHandle);
    if (FencePage != NULL)
        ok(*FencePage == 11, "NoGPUAccess initial fence is %I64u, expected 11\n", *FencePage);
    Value = 12;
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handle, &Value, 1, FALSE);
    ok_succeeded(Status, "NoGPUAccess CPU signal failed 0x%08lX\n", (long)Status);
    Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &Handle, &Value, 1, NULL, FALSE);
    ok_succeeded(Status, "NoGPUAccess CPU wait failed 0x%08lX\n", (long)Status);
    D3dkmtTestDestroySyncObject(pDestroy, Handle);

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.MonitoredFence.EngineAffinity = 2;
    Status = pCreate(&Create);
    /* Windows 11 accepts an engine affinity mask beyond the reported node
     * count instead of validating it at create time. */
    ok_succeeded(Status, "monitored fence with EngineAffinity 2 failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.MonitoredFence.Padding = 1;
    Status = pCreate(&Create);
    /* Windows 11 ignores the padding field rather than rejecting it. */
    ok_succeeded(Status, "monitored fence with Padding 1 failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.Flags.NoSignal = 1;
    Create.Info.MonitoredFence.InitialFenceValue = 3;
    Status = pCreate(&Create);
    ok_succeeded(Status, "NoSignal monitored fence create failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Handle = Create.hSyncObject;
        FencePage = (volatile const UINT64 *)Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
        Value = 4;
        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handle, &Value, 1, FALSE);
        ok_eq_hex(Status, STATUS_ACCESS_DENIED);
        if (FencePage != NULL)
            ok(*FencePage == 3, "NoSignal denial changed fence to %I64u\n", *FencePage);
        D3dkmtTestDestroySyncObject(pDestroy, Handle);
    }

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.Flags.NoWait = 1;
    Create.Info.MonitoredFence.InitialFenceValue = 5;
    Status = pCreate(&Create);
    ok_succeeded(Status, "NoWait monitored fence create failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Handle = Create.hSyncObject;
        Value = 6;
        Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(Event != NULL, "CreateEvent for NoWait test failed %lu\n", GetLastError());
        if (Event != NULL)
        {
            Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &Handle, &Value, 1, Event, FALSE);
            ok_eq_hex(Status, STATUS_ACCESS_DENIED);
            /* Win11 signals the caller event even when the wait request is refused. */
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0); }
            CloseHandle(Event);
        }
        D3dkmtTestDestroySyncObject(pDestroy, Handle);
    }

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.Flags.NoSignal = 1;
    Create.Info.Flags.NoWait = 1;
    Status = pCreate(&Create);
    ok_failed(Status, "NoSignal+NoWait monitored fence create succeeded\n");

    /*
     * TopOfPipeline is a valid native semantic only when the scheduler can
     * publish at the KMD submission boundary.  This stack does not implement
     * that boundary yet, so accepting the bit would lie about ordering.
     */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.TopOfPipeline = 1;
    Create.Info.Flags.NoGPUAccess = 1;
    Status = pCreate(&Create);
    /* Windows 11 implements top-of-pipeline monitored fences. */
    ok_succeeded(Status, "TopOfPipeline monitored fence failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);

    /* Sharing a fence exists so another *device* can wait on it, and a device
     * waits on the GPU side -- so NoGPUAccess contradicts Shared.  Measured on
     * Win11: refused. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.Shared = 1;
    Create.Info.Flags.NoGPUAccess = 1;
    ok_failed(pCreate(&Create), "Shared monitored fence with NoGPUAccess was accepted\n");

    /*
     * Monitored-fence sharing uses the native NT synchronization-object and
     * security contract.  The old process-global integer alias was not that
     * contract, so the flag must be refused until native sharing exists.
     */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.Shared = 1;
    Status = pCreate(&Create);
    /* Windows 11 refuses a shared monitored fence created without the NT
     * security parameters with STATUS_INVALID_PARAMETER. */
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    /* Legacy object types share through the same namespace. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_SYNCHRONIZATION_MUTEX;
    Create.Info.Flags.Shared = 1;
    Create.Info.SynchronizationMutex.InitialState = FALSE;
    Status = pCreate(&Create);
    ok_succeeded(Status, "Shared mutex create failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok(Create.Info.SharedHandle != 0, "Shared mutex published a zero share handle\n");
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    }

    /*
     * The periodic union arm is WDDM 2.2.  On a lower configured/reported
     * level, type gating takes precedence over its flag validation.
     */
    if (!DriverVersionKnown)
    {
        skip("driver version unavailable; periodic WDDM 2.2 cases skipped\n");
        goto Cleanup;
    }
    if (DriverVersion < KMT_DRIVERVERSION_WDDM_2_2)
    {
        memset(&Create, 0, sizeof(Create));
        Create.hDevice = hDevice;
        Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
        Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
        Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
        Status = pCreate(&Create);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        goto Cleanup;
    }

    /*
     * NoSignal and NoWait are mutually exclusive for every monitored-fence
     * variant, including a periodic monitored fence.
     */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
    Create.Info.Flags.NoSignal = 1;
    Create.Info.Flags.NoWait = 1;
    Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
    Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
    Status = pCreate(&Create);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    /* A periodic fence is advanced by display hardware, which is a GPU-side
     * write -- with NoGPUAccess nothing can move it, so it would sit at its
     * initial value looking healthy.  Measured on Win11: refused. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
    Create.Info.Flags.NoGPUAccess = 1;
    Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
    Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
    ok_failed(pCreate(&Create), "Periodic monitored fence with NoGPUAccess was accepted\n");

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
    Create.Info.Flags.TopOfPipeline = 1;
    Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
    Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
    Status = pCreate(&Create);
    /*
     * A periodic monitored fence carrying a flag the adapter cannot drive is
     * refused as a bad parameter, not as an unsupported operation: measured
     * on the Windows 11 baseline machine on 2026-12-29, where this create
     * returned STATUS_INVALID_PARAMETER (the 0xC000000D reported at
     * d3dkmt_sync2.c:1309 in .vm/hw/t005-win11/win11-s4.txt, run with the
     * frozen d3dkmt_apitest.exe md5 0bd8eaded425387407858b3ed93fde25).
     * drivers/directx/dxgkrnl/sync.c:1913 documents the same rule ("Windows
     * 11 reports a periodic monitored fence the adapter cannot drive as a
     * bad parameter rather than an unsupported operation").  AGENTS.md: when
     * Windows 11 fails a check too, the expectation is the bug; the kernel
     * already matches and needs no change.
     */
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
    Create.Info.Flags.Shared = 1;
    Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
    Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
    Status = pCreate(&Create);
    /*
     * A shared periodic fence without NtSecuritySharing is refused with
     * STATUS_INVALID_PARAMETER: sync.c:1889 on LiberNT and the same
     * 0xC000000D reported at d3dkmt_sync2.c:1318 in the 2026-12-29 Windows
     * 11 run .vm/hw/t005-win11/win11-s4.txt.  See the TopOfPipeline note
     * above for why the old STATUS_NOT_SUPPORTED expectation was the bug.
     */
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    /* A periodic monitored fence advances on its own vertical-blank cadence. */
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_PERIODIC_MONITORED_FENCE;
    Create.Info.PeriodicMonitoredFence.hAdapter = hAdapter;
    Create.Info.PeriodicMonitoredFence.VidPnTargetId = 0;
    Status = pCreate(&Create);
    /*
     * The Windows 11 baseline refuses a plain periodic monitored fence the
     * adapter cannot drive with STATUS_INVALID_PARAMETER (the 0xC000000D
     * reported at d3dkmt_sync2.c:1333 in .vm/hw/t005-win11/win11-s4.txt),
     * not STATUS_NOT_SUPPORTED, so the old skip-on-NOT_SUPPORTED /
     * expect-success branch contradicted the measurement; sync.c:1916 is the
     * matching documented kernel refusal.  An adapter that does drive the
     * periodic-notification callback pair returns success and the advance
     * checks below run.
     */
    ok(Status == STATUS_INVALID_PARAMETER || NT_SUCCESS(Status),
       "Periodic monitored fence create returned unexpected status 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        volatile UINT64 *Value = (volatile UINT64 *)Create.Info.PeriodicMonitoredFence.FenceValueCPUVirtualAddress;

        ok(Value != NULL, "Periodic fence exposed no CPU value mapping\n");
        if (Value != NULL)
        {
            UINT64 First = *Value;
            UINT Spin;

            for (Spin = 0; Spin < 200 && *Value == First; ++Spin)
                Sleep(10);
            ok(*Value > First, "Periodic fence did not advance (stuck at %I64u)\n", First);
        }
        D3dkmtTestDestroySyncObject(pDestroy, Create.hSyncObject);
    }

Cleanup:
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("Monitored fences need WDDM 2.0 headers\n");
#endif
}

static void Test_MonitoredFence_CpuBatchSemantics(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pSignal;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pWait;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 FenceCreate[2];
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 AccessCreate;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 LegacyCreate;
    D3DKMT_HANDLE hAdapter = 0;
    D3DKMT_HANDLE hDevice = 0;
    D3DKMT_HANDLE Handles[2];
    UINT64 Values[2];
    volatile const UINT64 *FencePages[2];
    HANDLE Event = NULL;
    HANDLE DuplicateEvent = NULL;
    NTSTATUS Status;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pSignal = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    pWait = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    if (!pCreate || !pDestroy || !pSignal || !pWait)
    {
        skip("monitored-fence batch entry points not exported\n");
        return;
    }
    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    hDevice = CreateTestDevice(hAdapter);
    if (hDevice == 0)
    {
        skip("CreateDevice failed\n");
        CloseAdapter(hAdapter);
        return;
    }

    memset(FenceCreate, 0, sizeof(FenceCreate));
    FenceCreate[0].hDevice = hDevice;
    FenceCreate[0].Info.Type = D3DDDI_MONITORED_FENCE;
    FenceCreate[0].Info.MonitoredFence.InitialFenceValue = 0;
    Status = pCreate(&FenceCreate[0]);
    if (!NT_SUCCESS(Status))
    {
        skip("first monitored fence create refused 0x%08lX\n", (long)Status);
        goto Cleanup;
    }
    FenceCreate[1].hDevice = hDevice;
    FenceCreate[1].Info.Type = D3DDDI_MONITORED_FENCE;
    FenceCreate[1].Info.MonitoredFence.InitialFenceValue = 0;
    Status = pCreate(&FenceCreate[1]);
    if (!NT_SUCCESS(Status))
    {
        skip("second monitored fence create refused 0x%08lX\n", (long)Status);
        goto Cleanup;
    }
    Handles[0] = FenceCreate[0].hSyncObject;
    Handles[1] = FenceCreate[1].hSyncObject;
    FencePages[0] = (volatile const UINT64 *)FenceCreate[0].Info.MonitoredFence.FenceValueCPUVirtualAddress;
    FencePages[1] = (volatile const UINT64 *)FenceCreate[1].Info.MonitoredFence.FenceValueCPUVirtualAddress;
    ok(FencePages[0] != NULL && FencePages[1] != NULL, "monitored fence pages must be mapped\n");
    if (FencePages[0] == NULL || FencePages[1] == NULL)
        goto Cleanup;

    /* Validation is transactional: a bad later handle cannot mutate the first fence. */
    Handles[1] = (D3DKMT_HANDLE)0xBAD0F002;
    Values[0] = 1;
    Values[1] = 1;
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, Handles, Values, ARRAYSIZE(Handles), FALSE);
    ok_failed(Status, "signal batch with a bad later handle succeeded\n");
    ok(*FencePages[0] == 0, "failed signal batch mutated the first fence to %I64u\n", *FencePages[0]);
    Handles[1] = FenceCreate[1].hSyncObject;

    /* WaitAll remains pending after the first condition and completes after both. */
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent for WaitAll failed %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;
    Status = D3dkmtTestWaitFromCpu(pWait, hDevice, Handles, Values, ARRAYSIZE(Handles), Event, FALSE);
    ok_succeeded(Status, "register WaitAll failed 0x%08lX\n", (long)Status);
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT); }
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[0], &Values[0], 1, FALSE);
    ok_succeeded(Status, "signal first WaitAll fence failed 0x%08lX\n", (long)Status);
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT); }
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[1], &Values[1], 1, FALSE);
    ok_succeeded(Status, "signal second WaitAll fence failed 0x%08lX\n", (long)Status);
    { DWORD Waited = WaitForSingleObject(Event, 2000); ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0); }
    CloseHandle(Event);
    Event = NULL;

    /* WaitAny completes when either requested fence reaches its target. */
    Values[0] = 2;
    Values[1] = 2;
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent for WaitAny failed %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;
    Status = D3dkmtTestWaitFromCpu(pWait, hDevice, Handles, Values, ARRAYSIZE(Handles), Event, TRUE);
    ok_succeeded(Status, "register WaitAny failed 0x%08lX\n", (long)Status);
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT); }
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[0], &Values[0], 1, FALSE);
    ok_succeeded(Status, "signal WaitAny fence failed 0x%08lX\n", (long)Status);
    { DWORD Waited = WaitForSingleObject(Event, 2000); ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0); }
    CloseHandle(Event);
    Event = NULL;

    /* The kernel references hAsyncEvent, so closing its user handle is safe. */
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent for close-handle test failed %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;
    ok(DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &DuplicateEvent, SYNCHRONIZE, FALSE, 0), "DuplicateHandle failed %lu\n", GetLastError());
    if (DuplicateEvent == NULL)
        goto Cleanup;
    Values[1] = 2;
    Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &Handles[1], &Values[1], 1, Event, FALSE);
    ok_succeeded(Status, "register close-handle wait failed 0x%08lX\n", (long)Status);
    CloseHandle(Event);
    Event = NULL;
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[1], &Values[1], 1, FALSE);
    ok_succeeded(Status, "signal close-handle wait failed 0x%08lX\n", (long)Status);
    { DWORD Waited = WaitForSingleObject(DuplicateEvent, 2000); ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0); }
    CloseHandle(DuplicateEvent);
    DuplicateEvent = NULL;

    /* Default publication is monotonic; AllowFenceRewind explicitly lowers it. */
    Values[0] = 10;
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[0], &Values[0], 1, FALSE);
    ok_succeeded(Status, "signal fence to 10 failed 0x%08lX\n", (long)Status);
    ok(*FencePages[0] == 10, "fence page should be 10, got %I64u\n", *FencePages[0]);
    /* Signalling backwards without AllowFenceRewind is refused outright.  It
     * used to return success and quietly not move, so a caller was told its
     * signal had landed while the fence never changed -- measured on Win11 as
     * STATUS_INVALID_PARAMETER. */
    Values[0] = 5;
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[0], &Values[0], 1, FALSE);
    ok_failed(Status, "default lower signal was accepted\n");
    ok(*FencePages[0] == 10, "refused lower signal rewound fence to %I64u\n", *FencePages[0]);
    Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &Handles[0], &Values[0], 1, TRUE);
    ok_succeeded(Status, "AllowFenceRewind signal failed 0x%08lX\n", (long)Status);
    ok(*FencePages[0] == 5, "AllowFenceRewind should lower fence to 5, got %I64u\n", *FencePages[0]);

    /* A denied second object rejects the whole signal batch before the first
     * object can be mutated. */
    memset(&AccessCreate, 0, sizeof(AccessCreate));
    AccessCreate.hDevice = hDevice;
    AccessCreate.Info.Type = D3DDDI_MONITORED_FENCE;
    AccessCreate.Info.Flags.NoGPUAccess = 1;
    AccessCreate.Info.Flags.NoSignal = 1;
    Status = pCreate(&AccessCreate);
    ok_succeeded(Status, "NoSignal batch fence create failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Handles[0] = FenceCreate[0].hSyncObject;
        Handles[1] = AccessCreate.hSyncObject;
        Values[0] = 6;
        Values[1] = 1;
        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, Handles, Values, ARRAYSIZE(Handles), FALSE);
        ok_eq_hex(Status, STATUS_ACCESS_DENIED);
        ok(*FencePages[0] == 5, "denied second signal object mutated the first fence to %I64u\n", *FencePages[0]);
        D3dkmtTestDestroySyncObject(pDestroy, AccessCreate.hSyncObject);
        AccessCreate.hSyncObject = 0;
    }

    /* NoWait is likewise request-atomic and cannot register the event after
     * validating an otherwise eligible first object. */
    memset(&AccessCreate, 0, sizeof(AccessCreate));
    AccessCreate.hDevice = hDevice;
    AccessCreate.Info.Type = D3DDDI_MONITORED_FENCE;
    AccessCreate.Info.Flags.NoGPUAccess = 1;
    AccessCreate.Info.Flags.NoWait = 1;
    Status = pCreate(&AccessCreate);
    ok_succeeded(Status, "NoWait batch fence create failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        Handles[0] = FenceCreate[0].hSyncObject;
        Handles[1] = AccessCreate.hSyncObject;
        Values[0] = 6;
        Values[1] = 1;
        Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(Event != NULL, "CreateEvent for NoWait batch failed %lu\n", GetLastError());
        if (Event != NULL)
        {
            Status = D3dkmtTestWaitFromCpu(pWait, hDevice, Handles, Values, ARRAYSIZE(Handles), Event, FALSE);
            ok_eq_hex(Status, STATUS_ACCESS_DENIED);
            /* Win11 signals the caller event even when the wait request is refused. */
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0); }
            CloseHandle(Event);
            Event = NULL;
        }
        D3dkmtTestDestroySyncObject(pDestroy, AccessCreate.hSyncObject);
        AccessCreate.hSyncObject = 0;
    }

    /* Registering an asynchronous wait requires event-modify access, not
     * merely the ability to wait on the event. */
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent for access test failed %lu\n", GetLastError());
    if (Event != NULL)
    {
        ok(DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &DuplicateEvent, SYNCHRONIZE, FALSE, 0), "DuplicateHandle for access test failed %lu\n", GetLastError());
        if (DuplicateEvent != NULL)
        {
            Handles[0] = FenceCreate[0].hSyncObject;
            Values[0] = 6;
            Status = D3dkmtTestWaitFromCpu(pWait, hDevice, Handles, Values, 1, DuplicateEvent, FALSE);
            ok_eq_hex(Status, STATUS_ACCESS_DENIED);
            { DWORD Waited = WaitForSingleObject(Event, 0); ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT); }
            CloseHandle(DuplicateEvent);
            DuplicateEvent = NULL;
        }
        CloseHandle(Event);
        Event = NULL;
    }

    /* Legacy synchronization objects cannot be passed to FromCpu operations. */
    memset(&LegacyCreate, 0, sizeof(LegacyCreate));
    LegacyCreate.hDevice = hDevice;
    LegacyCreate.Info.Type = D3DDDI_SYNCHRONIZATION_MUTEX;
    LegacyCreate.Info.SynchronizationMutex.InitialState = FALSE;
    Status = pCreate(&LegacyCreate);
    if (NT_SUCCESS(Status))
    {
        D3DKMT_HANDLE LegacyHandle = LegacyCreate.hSyncObject;
        UINT64 LegacyValue = 1;

        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &LegacyHandle, &LegacyValue, 1, FALSE);
        ok_failed(Status, "SignalSynchronizationObjectFromCpu accepted a legacy mutex\n");
        D3dkmtTestDestroySyncObject(pDestroy, LegacyHandle);
    }
    else
    {
        skip("legacy mutex create refused; wrong-type FromCpu case skipped\n");
    }

    Cleanup:
    if (DuplicateEvent != NULL)
        CloseHandle(DuplicateEvent);
    if (Event != NULL)
        CloseHandle(Event);
    D3dkmtTestDestroySyncObject(pDestroy, FenceCreate[1].hSyncObject);
    D3dkmtTestDestroySyncObject(pDestroy, FenceCreate[0].hSyncObject);
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("Monitored fences need WDDM 2.0 headers\n");
#endif
}

static NTSTATUS
D3dkmtTestCreateMonitoredFenceHelper(
    _In_ PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate,
    _In_ D3DKMT_HANDLE hDevice,
    _In_ UINT64 InitialValue,
    _Out_ D3DKMT_HANDLE *phSyncObject,
    _Out_ volatile UINT64 **ppPage)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    NTSTATUS Status;

    *phSyncObject = 0;
    *ppPage = NULL;
    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.MonitoredFence.InitialFenceValue = InitialValue;
    Create.Info.MonitoredFence.EngineAffinity = 1;
    Status = pCreate(&Create);
    if (NT_SUCCESS(Status))
    {
        *phSyncObject = Create.hSyncObject;
        *ppPage = (volatile UINT64 *)Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    }
    return Status;
}

static void
Test_MonitoredFence_GpuMonotonicityAndRewindBatch(void)
{
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pSignalCpu;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pWaitCpu;
    PFND3DKMT_CREATECONTEXTVIRTUAL pCreateCtx;
    PFND3DKMT_DESTROYCONTEXT pDestroyCtx;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU pSignalGpu;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU pWaitGpu;
    D3DKMT_HANDLE hAdapter = 0, hDevice = 0;
    D3DKMT_HANDLE CtxA = 0, CtxB = 0;
    D3DKMT_HANDLE F1 = 0, F2 = 0, Gate = 0, Target = 0, Done = 0;
    volatile UINT64 *P1 = NULL, *P2 = NULL, *GatePage = NULL, *TargetPage = NULL, *DonePage = NULL;
    HANDLE TargetEvent = NULL, OooTargetEvent = NULL, DoneEvent = NULL;
    D3DKMT_CREATECONTEXTVIRTUAL CtxCreate;
    D3DKMT_DESTROYCONTEXT CtxDestroy;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU GpuSig;
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU GpuWait;
    D3DKMT_HANDLE BatchHandles[2];
    UINT64 BatchValues[2];
    UINT64 Val;
    NTSTATUS Status;
    DWORD WaitRes;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pSignalCpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    pWaitCpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pCreateCtx = (PFND3DKMT_CREATECONTEXTVIRTUAL)LoadD3DKMTProc("D3DKMTCreateContextVirtual");
    pDestroyCtx = (PFND3DKMT_DESTROYCONTEXT)LoadD3DKMTProc("D3DKMTDestroyContext");
    pSignalGpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromGpu");
    pWaitGpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromGpu");
    if (!pCreate || !pDestroy || !pSignalCpu || !pWaitCpu || !pCreateCtx || !pDestroyCtx || !pSignalGpu || !pWaitGpu)
    {
        skip("Required D3DKMT entry points missing for GPU monotonicity check\n");
        return;
    }

    hAdapter = OpenRenderAdapter();
    if (!hAdapter)
    {
        skip("No render adapter for GPU monotonicity check\n");
        return;
    }
    hDevice = CreateTestDevice(hAdapter);
    if (!hDevice)
    {
        skip("CreateTestDevice failed for GPU monotonicity check\n");
        CloseAdapter(hAdapter);
        return;
    }

    /* Atomic batch rejection on CPU lower value (measured on Win11: STATUS_INVALID_PARAMETER, no partial mutation). */
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 10, &F1, &P1);
    ok_succeeded(Status, "create F1 failed 0x%08lX\n", (long)Status);
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 0, &F2, &P2);
    ok_succeeded(Status, "create F2 failed 0x%08lX\n", (long)Status);
    if (F1 && F2 && P1 && P2)
    {
        BatchHandles[0] = F1;
        BatchHandles[1] = F2;
        BatchValues[0] = 8;
        BatchValues[1] = 5;
        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, BatchHandles, BatchValues, 2, FALSE);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok(*P1 == 10 && *P2 == 0, "refused lower batch mutated pages (%I64u, %I64u)\n", *P1, *P2);
    }
    D3dkmtTestDestroySyncObject(pDestroy, F1);
    D3dkmtTestDestroySyncObject(pDestroy, F2);
    F1 = F2 = 0;

    memset(&CtxCreate, 0, sizeof(CtxCreate));
    CtxCreate.hDevice = hDevice;
    CtxCreate.EngineAffinity = 1;
    CtxCreate.Flags.NullRendering = 1;
    Status = pCreateCtx(&CtxCreate);
    if (NT_SUCCESS(Status))
    {
        CtxA = CtxCreate.hContext;
        memset(&CtxCreate, 0, sizeof(CtxCreate));
        CtxCreate.hDevice = hDevice;
        CtxCreate.EngineAffinity = 1;
        CtxCreate.Flags.NullRendering = 1;
        Status = pCreateCtx(&CtxCreate);
        if (NT_SUCCESS(Status))
            CtxB = CtxCreate.hContext;
    }
    if (!CtxA || !CtxB)
    {
        skip("CreateContextVirtual(NullRendering) unavailable on adapter\n");
        goto Cleanup;
    }

    TargetEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    OooTargetEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    DoneEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(TargetEvent != NULL && OooTargetEvent != NULL && DoneEvent != NULL, "CreateEventW failed\n");
    if (!TargetEvent || !OooTargetEvent || !DoneEvent)
        goto Cleanup;

    /* GPU progress 10 -> lower CPU signal refused, higher accepted, AllowFenceRewind rewinds and resumes advancing. */
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 0, &Target, &TargetPage);
    ok_succeeded(Status, "create Target fence failed 0x%08lX\n", (long)Status);
    if (Target && TargetPage)
    {
        Val = 10;
        memset(&GpuSig, 0, sizeof(GpuSig));
        GpuSig.hContext = CtxA;
        GpuSig.ObjectCount = 1;
        GpuSig.ObjectHandleArray = &Target;
        GpuSig.MonitoredFenceValueArray = &Val;
        Status = pSignalGpu(&GpuSig);
        ok_succeeded(Status, "GPU Signal(10) failed 0x%08lX\n", (long)Status);
        if (NT_SUCCESS(Status))
        {
            Status = D3dkmtTestWaitFromCpu(pWaitCpu, hDevice, &Target, &Val, 1, TargetEvent, FALSE);
            ok_succeeded(Status, "WaitFromCpu(10) failed 0x%08lX\n", (long)Status);
            if (NT_SUCCESS(Status))
            {
                WaitRes = WaitForSingleObject(TargetEvent, 3000);
                ok_eq_ulong(WaitRes, (DWORD)WAIT_OBJECT_0);
                if (WaitRes == WAIT_OBJECT_0)
                {
                    ok(*TargetPage == 10, "expected page 10 after GPU signal, got %I64u\n", *TargetPage);
                    if (*TargetPage == 10)
                    {
                        Val = 8;
                        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Target, &Val, 1, FALSE);
                        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
                        ok(*TargetPage == 10, "lower CPU signal moved page to %I64u\n", *TargetPage);

                        Val = 11;
                        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Target, &Val, 1, FALSE);
                        ok_succeeded(Status, "CPU Signal(11) failed 0x%08lX\n", (long)Status);
                        ok(*TargetPage == 11, "expected page 11, got %I64u\n", *TargetPage);

                        Val = 3;
                        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Target, &Val, 1, TRUE);
                        ok_succeeded(Status, "CPU Signal(3, rewind=1) failed 0x%08lX\n", (long)Status);
                        if (NT_SUCCESS(Status))
                        {
                            ok(*TargetPage == 3, "expected page 3 after rewind, got %I64u\n", *TargetPage);

                            Val = 4;
                            Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Target, &Val, 1, FALSE);
                            ok_succeeded(Status, "CPU Signal(4) after rewind failed 0x%08lX\n", (long)Status);
                            ok(*TargetPage == 4, "expected page 4 after rewind advance, got %I64u\n", *TargetPage);
                        }
                    }
                }
            }
        }
        D3dkmtTestDestroySyncObject(pDestroy, Target);
        Target = 0;
        TargetPage = NULL;
    }

    /* Two-context out-of-order retirement: CtxA queued Signal(5) behind Gate completes after CtxB Signal(10), never lowering page below 10. */
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 0, &Gate, &GatePage);
    ok_succeeded(Status, "create Gate failed 0x%08lX\n", (long)Status);
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 0, &Target, &TargetPage);
    ok_succeeded(Status, "create OOO Target failed 0x%08lX\n", (long)Status);
    Status = D3dkmtTestCreateMonitoredFenceHelper(pCreate, hDevice, 0, &Done, &DonePage);
    ok_succeeded(Status, "create Done failed 0x%08lX\n", (long)Status);
    if (Gate && Target && Done && TargetPage && DonePage)
    {
        Val = 1;
        memset(&GpuWait, 0, sizeof(GpuWait));
        GpuWait.hContext = CtxA;
        GpuWait.ObjectCount = 1;
        GpuWait.ObjectHandleArray = &Gate;
        GpuWait.MonitoredFenceValueArray = &Val;
        Status = pWaitGpu(&GpuWait);
        ok_succeeded(Status, "CtxA WaitGpu(Gate, 1) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Val = 5;
        memset(&GpuSig, 0, sizeof(GpuSig));
        GpuSig.hContext = CtxA;
        GpuSig.ObjectCount = 1;
        GpuSig.ObjectHandleArray = &Target;
        GpuSig.MonitoredFenceValueArray = &Val;
        Status = pSignalGpu(&GpuSig);
        ok_succeeded(Status, "CtxA SignalGpu(5) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Val = 1;
        GpuSig.ObjectHandleArray = &Done;
        GpuSig.MonitoredFenceValueArray = &Val;
        Status = pSignalGpu(&GpuSig);
        ok_succeeded(Status, "CtxA SignalGpu(Done, 1) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Val = 10;
        GpuSig.hContext = CtxB;
        GpuSig.ObjectHandleArray = &Target;
        GpuSig.MonitoredFenceValueArray = &Val;
        Status = pSignalGpu(&GpuSig);
        ok_succeeded(Status, "CtxB SignalGpu(10) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Status = D3dkmtTestWaitFromCpu(pWaitCpu, hDevice, &Target, &Val, 1, OooTargetEvent, FALSE);
        ok_succeeded(Status, "WaitFromCpu(Target, 10) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        WaitRes = WaitForSingleObject(OooTargetEvent, 3000);
        ok_eq_ulong(WaitRes, (DWORD)WAIT_OBJECT_0);
        if (WaitRes != WAIT_OBJECT_0)
            goto Cleanup;
        ok(*TargetPage == 10, "expected Target page 10 from CtxB, got %I64u\n", *TargetPage);
        if (*TargetPage != 10)
            goto Cleanup;

        Val = 1;
        Status = D3dkmtTestSignalFromCpu(pSignalCpu, hDevice, &Gate, &Val, 1, FALSE);
        ok_succeeded(Status, "CPU Signal(Gate, 1) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Status = D3dkmtTestWaitFromCpu(pWaitCpu, hDevice, &Done, &Val, 1, DoneEvent, FALSE);
        ok_succeeded(Status, "WaitFromCpu(Done, 1) failed 0x%08lX\n", (long)Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        WaitRes = WaitForSingleObject(DoneEvent, 3000);
        ok_eq_ulong(WaitRes, (DWORD)WAIT_OBJECT_0);
        if (WaitRes == WAIT_OBJECT_0)
        {
            ok(*DonePage == 1, "expected Done page 1, got %I64u\n", *DonePage);
            ok(*TargetPage == 10, "late out-of-order retirement lowered Target page to %I64u\n", *TargetPage);
        }
    }

Cleanup:
    D3dkmtTestDestroySyncObject(pDestroy, Done);
    D3dkmtTestDestroySyncObject(pDestroy, Target);
    D3dkmtTestDestroySyncObject(pDestroy, Gate);
    if (DoneEvent)
        CloseHandle(DoneEvent);
    if (OooTargetEvent)
        CloseHandle(OooTargetEvent);
    if (TargetEvent)
        CloseHandle(TargetEvent);
    if (CtxB)
    {
        memset(&CtxDestroy, 0, sizeof(CtxDestroy));
        CtxDestroy.hContext = CtxB;
        pDestroyCtx(&CtxDestroy);
    }
    if (CtxA)
    {
        memset(&CtxDestroy, 0, sizeof(CtxDestroy));
        CtxDestroy.hContext = CtxA;
        pDestroyCtx(&CtxDestroy);
    }
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
}

/* Repeated async waits on one event must stay independent and honor target order. */
static void
Test_MonitoredFence_RepeatedAsyncEventWaits(void)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pCreate;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pDestroy;
    PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pWait;
    PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pSignal;
    D3DKMT_HANDLE hAdapter = 0;
    D3DKMT_HANDLE hDevice = 0;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 FenceCreate;
    D3DKMT_HANDLE FenceHandle;
    HANDLE AutoEvent = NULL;
    HANDLE ManualEvent = NULL;
    UINT64 TargetValue;
    DWORD Waited;
    NTSTATUS Status;

    pCreate = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pDestroy = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pWait = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pSignal = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    if (pCreate == NULL || pDestroy == NULL || pWait == NULL || pSignal == NULL)
    {
        skip("FromCpu D3DKMT entrypoints missing\n");
        return;
    }

    hAdapter = OpenAdapterFromDisplay1();
    if (hAdapter == 0)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    hDevice = CreateTestDevice(hAdapter);
    if (hDevice == 0)
    {
        skip("CreateDevice failed\n");
        CloseAdapter(hAdapter);
        return;
    }

    memset(&FenceCreate, 0, sizeof(FenceCreate));
    FenceCreate.hDevice = hDevice;
    FenceCreate.Info.Type = D3DDDI_MONITORED_FENCE;
    FenceCreate.Info.MonitoredFence.InitialFenceValue = 0;
    Status = pCreate(&FenceCreate);
    if (!NT_SUCCESS(Status))
    {
        skip("monitored fence create refused 0x%08lX\n", (long)Status);
        DestroyTestDevice(hDevice);
        CloseAdapter(hAdapter);
        return;
    }
    FenceHandle = FenceCreate.hSyncObject;

    AutoEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ManualEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(AutoEvent != NULL && ManualEvent != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (AutoEvent != NULL && ManualEvent != NULL)
    {
        /* Register higher target 15 before 10 on the same auto-reset event. */
        TargetValue = 15;
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, AutoEvent, FALSE);
        ok_succeeded(Status, "wait 15 failed 0x%08lX\n", (long)Status);
        TargetValue = 10;
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, AutoEvent, FALSE);
        ok_succeeded(Status, "wait 10 failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT);

        TargetValue = 10;
        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &FenceHandle, &TargetValue, 1, FALSE);
        ok_succeeded(Status, "signal 10 failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT);

        TargetValue = 15;
        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &FenceHandle, &TargetValue, 1, FALSE);
        ok_succeeded(Status, "signal 15 failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0);

        /* Manual-reset event stays unsignaled after ResetEvent with repeated waits. */
        TargetValue = 20;
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, ManualEvent, FALSE);
        ok_succeeded(Status, "first manual wait 20 failed 0x%08lX\n", (long)Status);
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, ManualEvent, FALSE);
        ok_succeeded(Status, "second manual wait 20 failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(ManualEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT);

        Status = D3dkmtTestSignalFromCpu(pSignal, hDevice, &FenceHandle, &TargetValue, 1, FALSE);
        ok_succeeded(Status, "signal 20 failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(ManualEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0);
        ResetEvent(ManualEvent);
        Waited = WaitForSingleObject(ManualEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_TIMEOUT);

        /* Satisfied repeated waits for the same target still signal each call. */
        TargetValue = 20;
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, AutoEvent, FALSE);
        ok_succeeded(Status, "first satisfied wait failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0);
        Status = D3dkmtTestWaitFromCpu(pWait, hDevice, &FenceHandle, &TargetValue, 1, AutoEvent, FALSE);
        ok_succeeded(Status, "second satisfied wait failed 0x%08lX\n", (long)Status);
        Waited = WaitForSingleObject(AutoEvent, 0);
        ok_eq_ulong(Waited, (DWORD)WAIT_OBJECT_0);
    }

    if (ManualEvent != NULL)
        CloseHandle(ManualEvent);
    if (AutoEvent != NULL)
        CloseHandle(AutoEvent);
    D3dkmtTestDestroySyncObject(pDestroy, FenceHandle);
    DestroyTestDevice(hDevice);
    CloseAdapter(hAdapter);
#else
    skip("Monitored fences need WDDM 2.0 headers\n");
#endif
}

START_TEST(sync2)
{
    Test_CreateSyncObject2_NullArg();
    Test_WaitForSyncObject2_NullArg();
    Test_SignalSyncObject2_NullArg();
    Test_WaitForSyncObjectFromCpu_NullArg();
    Test_SignalSyncObjectFromCpu_NullArg();
    Test_SignalSyncObjectFromGpu_NullArg();
    Test_CreateSyncObject2_NormalizedState();
    Test_CreateSyncObject2_ReservedFlags();
    Test_MonitoredFence_Lifecycle();
    Test_MonitoredFence_CpuValuePage();
    Test_MonitoredFence_AccessFlags();
    Test_MonitoredFence_CpuBatchSemantics();
    Test_MonitoredFence_GpuMonotonicityAndRewindBatch();
    Test_MonitoredFence_RepeatedAsyncEventWaits();
    Test_SignalSyncObject2_FenceValueWithoutFence();
    Test_WaitSyncObject2_FenceBeforeSignal();
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_0)
    Test_KmdCpuEvent_LifecycleAndKnownEscape();
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_2)
    Test_KmdCpuEvent_FeatureNegotiation();
#endif
#endif
}
