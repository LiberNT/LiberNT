/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The miniport interface-version allow-list admits the WDDM 3.0
 *              family base and refuses the bases no shipping miniport declares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* Include the real library so the gate under test is the shipped one, not a
 * copy. The handshake routines are never called here; they are stubbed below
 * only so the translation unit links. */
#include "sdk/lib/drivers/displib/displib.c"
#include <hostrt.h>

/* Stub the dxgkrnl binding surface that DxgkInitialize and its siblings reach
 * for. DisplibIsSupportedVersion runs before any of these and needs none. */
NTSTATUS NTAPI ZwLoadDriver(PUNICODE_STRING DriverServiceName)
{
    return STATUS_DEVICE_DOES_NOT_EXIST;
}

NTSTATUS NTAPI ZwUnloadDriver(PUNICODE_STRING DriverServiceName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING ObjectName, ACCESS_MASK DesiredAccess,
                                        PFILE_OBJECT *FileObject, PDEVICE_OBJECT *DeviceObject)
{
    *FileObject = NULL;
    *DeviceObject = NULL;
    return STATUS_DEVICE_DOES_NOT_EXIST;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                          ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                          BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    return NULL;
}

NTSTATUS NTAPI IoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return STATUS_DEVICE_DOES_NOT_EXIST;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return 0;
}

VOID NTAPI KeInitializeEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State)
{
}

static void test_family_base_is_admitted(void)
{
    /* The WDDM 3.0 family base: published as D3D_UMD_INTERFACE_VERSION_WDDM3_0
     * (psdk/d3dukmdt.h:139-140) and written by nvlddmkm on Windows 11
     * (issue #3639). The kernel already maps it to 3.0 (object_core.c:204),
     * so displib must not reject it before the kernel is reached. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0xF000) == TRUE, "the WDDM 3.0 family base is admitted");

    /* The published WDDM 3.0 KMD revision stays admitted. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(DXGKDDI_INTERFACE_VERSION_WDDM3_0) == TRUE, "the WDDM 3.0 revision is admitted");
    HOST_CHECK_MSG(DXGKDDI_INTERFACE_VERSION_WDDM3_0 == 0xF003UL, "the WDDM 3.0 KMD selector is 0xF003");
}

static void test_other_bases_stay_refused(void)
{
    /* The 3.1 and 3.2 family bases are published only on the UMD side
     * (d3dukmdt.h:142,145) and no shipping miniport has been observed
     * declaring them, so per the same rule that lets 0xF000 in they stay out
     * until a driver is seen writing them. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0x10000) == FALSE, "the WDDM 3.1 family base is refused: no miniport declares it");
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0x11000) == FALSE, "the WDDM 3.2 family base is refused: no miniport declares it");

    /* No published table gives a WDDM 2.2 base, so 0x7000 is unknown, not a
     * lower revision. Matches the kernel gate and the DxgkAdapterCaps pin. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0x7000) == FALSE, "an unpublished 2.2 base is refused");
}

static void test_named_revisions_and_win10_remain(void)
{
    /* The named KMD revisions the list carried before stay admitted. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(DXGKDDI_INTERFACE_VERSION_WDDM3_2) == TRUE, "3.2 stays admitted");
    HOST_CHECK_MSG(DisplibIsSupportedVersion(DXGKDDI_INTERFACE_VERSION_WDDM2_9) == TRUE, "2.9 stays admitted");
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0x5022) == TRUE, "Windows 10 10240 WDDM 2.0 stays admitted");

    /* A revision not in the table is refused. */
    HOST_CHECK_MSG(DisplibIsSupportedVersion(0x4000) == FALSE, "an unlisted revision is refused");
}

int
main(void)
{
    test_family_base_is_admitted();
    test_other_bases_stay_refused();
    test_named_revisions_and_win10_remain();
    HOST_CHECK_DONE();
    return 0;
}
