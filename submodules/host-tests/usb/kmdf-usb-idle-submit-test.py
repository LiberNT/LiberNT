#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A KMDF USB selective suspend request reaches the bus and its cancel completes it
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
wdf = root / 'sdk/lib/drivers/wdf/shared/irphandlers/pnp'

def extract(path, header, name):
    source = path.read_text()
    match = re.search(r'(?ms)^' + header + r'\nFxPkgPnp::' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL: FxPkgPnp::%s not found in %s' % (name, path.name))
        sys.exit(1)
    return match.group(0) + '\n'

functions = extract(wdf / 'km/powerpolicystatemachinekm.cpp', 'VOID', 'PowerPolicySubmitUsbIdleNotification')
functions += extract(wdf / 'km/powerpolicystatemachinekm.cpp', 'VOID', 'PowerPolicyCancelUsbSS')
functions += extract(wdf / 'powerpolicystatemachine.cpp', 'NTSTATUS', '_PowerPolicyUsbSelectiveSuspendCompletionRoutine')

fixture = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef void VOID, *PVOID;
#define TRUE 1
#define FALSE 0
#define __in
#define __inout
#define __in_xcount_opt(x)
#define __drv_sameIRQL
#define FX_IS_KERNEL_MODE 1
#define FX_IS_USER_MODE 0
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define DoTraceLevelMessage(...) ((void)0)
#define ROSWDFNOTIMPLEMENTED ((void)0)
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define FILE_DEVICE_USB 0x22
#define USB_IDLE_NOTIFICATION 9
#define METHOD_NEITHER 3
#define FILE_ANY_ACCESS 0
#define CTL_CODE(t, f, m, a) (((t) << 16) | ((a) << 14) | ((f) << 2) | (m))
#define IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION CTL_CODE(FILE_DEVICE_USB, USB_IDLE_NOTIFICATION, METHOD_NEITHER, FILE_ANY_ACCESS)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)

typedef struct _DEVICE_OBJECT { int Id; } DEVICE_OBJECT, *MdDeviceObject;
struct IRP;
typedef IRP *MdIrp;
typedef NTSTATUS (*MdCompletionRoutine)(MdDeviceObject, MdIrp, PVOID);
typedef VOID (*USB_IDLE_CALLBACK)(PVOID);
typedef struct { USB_IDLE_CALLBACK IdleCallback; PVOID IdleContext; } USB_IDLE_CALLBACK_INFO;

struct IRP
{
    int Reused;
    int Sends;
    NTSTATUS Status;
    BOOLEAN Pending;
    BOOLEAN CancelFlag;
    UCHAR Major;
    ULONG Ioctl;
    ULONG InputLength;
    PVOID Type3InputBuffer;
    MdDeviceObject SentTo;
    MdDeviceObject RoutineDevice;
    MdCompletionRoutine Routine;
    PVOID Context;
    NTSTATUS RoutineResult;
};

class FxIrp
{
public:
    MdIrp m_Irp;
    FxIrp() : m_Irp(NULL) {}
    FxIrp(MdIrp Irp) : m_Irp(Irp) {}
    MdIrp GetIrp() { return m_Irp; }
    NTSTATUS GetStatus() { return m_Irp->Status; }
    VOID SetIrp(MdIrp Irp) { m_Irp = Irp; }
    VOID Reuse(NTSTATUS Status = STATUS_SUCCESS)
    {
        CHECK(!m_Irp->Pending);
        m_Irp->Reused++;
        m_Irp->Status = Status;
        m_Irp->CancelFlag = FALSE;
        m_Irp->Major = 0;
        m_Irp->Ioctl = 0;
        m_Irp->InputLength = 0;
        m_Irp->Type3InputBuffer = NULL;
        m_Irp->Routine = NULL;
        m_Irp->Context = NULL;
        m_Irp->RoutineDevice = NULL;
    }
    VOID SetCompletionRoutineEx(MdDeviceObject DeviceObject, MdCompletionRoutine Routine, PVOID Context,
                                BOOLEAN OnSuccess = TRUE, BOOLEAN OnError = TRUE, BOOLEAN OnCancel = TRUE)
    {
        CHECK(OnSuccess && OnError && OnCancel);
        m_Irp->RoutineDevice = DeviceObject;
        m_Irp->Routine = Routine;
        m_Irp->Context = Context;
    }
    VOID SetMajorFunction(UCHAR Major) { m_Irp->Major = Major; }
    VOID SetParameterIoctlCode(ULONG Code) { m_Irp->Ioctl = Code; }
    VOID SetParameterIoctlInputBufferLength(ULONG Length) { m_Irp->InputLength = Length; }
    VOID SetParameterIoctlType3InputBuffer(PVOID Buffer) { m_Irp->Type3InputBuffer = Buffer; }
    NTSTATUS CallDriver(MdDeviceObject DeviceObject)
    {
        CHECK(!m_Irp->Pending);
        m_Irp->SentTo = DeviceObject;
        m_Irp->Pending = TRUE;
        m_Irp->Sends++;
        return STATUS_PENDING;
    }
    BOOLEAN Cancel()
    {
        m_Irp->CancelFlag = TRUE;
        if (!m_Irp->Pending)
            return FALSE;
        m_Irp->Pending = FALSE;
        m_Irp->Status = STATUS_CANCELLED;
        CHECK(m_Irp->Routine != NULL);
        if (m_Irp->Routine)
            m_Irp->RoutineResult = m_Irp->Routine(m_Irp->RoutineDevice, m_Irp, m_Irp->Context);
        return TRUE;
    }
};

struct FxAutoIrp : public FxIrp {};

enum FxPowerPolicyEvent { PwrPolNull = 0, PwrPolUsbSelectiveSuspendCompleted = 0x00010000 };

struct FxUsbIdleInfo
{
    PVOID m_IdleCallbackEvent;
    FxAutoIrp m_IdleIrp;
    USB_IDLE_CALLBACK_INFO m_CallbackInfo;
    BOOLEAN m_EventDropped;
};
struct FxPowerPolicyOwnerSettings { FxUsbIdleInfo *m_UsbIdle; };
struct FxPowerPolicyMachine { FxPowerPolicyOwnerSettings *m_Owner; };

class FxDevice
{
public:
    MdDeviceObject Self;
    MdDeviceObject Attached;
    MdDeviceObject GetDeviceObject() { return Self; }
    MdDeviceObject GetAttachedDevice() { return Attached; }
};

class FxPkgPnp
{
public:
    FxPowerPolicyMachine m_PowerPolicyMachine;
    FxDevice *m_Device;
    FxPowerPolicyEvent Events[8];
    int EventCount;
    PVOID GetDriverGlobals() { return NULL; }
    VOID PowerPolicyProcessEvent(FxPowerPolicyEvent Event, BOOLEAN ProcessEventOnDifferentThread = FALSE)
    {
        CHECK(!ProcessEventOnDifferentThread);
        if (EventCount < 8)
            Events[EventCount] = Event;
        EventCount++;
    }
    VOID PowerPolicySubmitUsbIdleNotification(VOID);
    VOID PowerPolicyCancelUsbSS(VOID);
    static NTSTATUS _PowerPolicyUsbSelectiveSuspendCompletionRoutine(MdDeviceObject DeviceObject, MdIrp Irp, PVOID Context);
};
''' + functions + r'''
int main(void)
{
    DEVICE_OBJECT Self = { 1 }, Lower = { 2 };
    IRP Irp;
    FxDevice Device;
    FxUsbIdleInfo Idle;
    FxPowerPolicyOwnerSettings Owner;
    FxPkgPnp Pkg;
    int Round;

    memset(&Irp, 0, sizeof(Irp));
    memset(&Idle, 0, sizeof(Idle));
    Device.Self = &Self;
    Device.Attached = &Lower;
    Idle.m_IdleIrp.SetIrp(&Irp);
    Owner.m_UsbIdle = &Idle;
    Pkg.m_PowerPolicyMachine.m_Owner = &Owner;
    Pkg.m_Device = &Device;
    Pkg.EventCount = 0;

    for (Round = 0; Round < 2; Round++)
    {
        Idle.m_EventDropped = TRUE;
        Pkg.PowerPolicySubmitUsbIdleNotification();
        CHECK(Irp.Sends == Round + 1);
        CHECK(Irp.Reused == Round + 1);
        CHECK(Irp.Pending);
        CHECK(Irp.SentTo == &Lower);
        CHECK(Irp.Major == IRP_MJ_INTERNAL_DEVICE_CONTROL);
        CHECK(Irp.Ioctl == IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION);
        CHECK(Irp.Type3InputBuffer == &Idle.m_CallbackInfo);
        CHECK(Irp.InputLength == sizeof(Idle.m_CallbackInfo));
        CHECK(Irp.RoutineDevice == &Self);
        CHECK(Irp.Routine == FxPkgPnp::_PowerPolicyUsbSelectiveSuspendCompletionRoutine);
        CHECK(Irp.Context == &Pkg);
        CHECK(!Idle.m_EventDropped);
        CHECK(Pkg.EventCount == Round);

        Pkg.PowerPolicyCancelUsbSS();
        CHECK(Irp.CancelFlag);
        CHECK(!Irp.Pending);
        CHECK(Irp.RoutineResult == STATUS_MORE_PROCESSING_REQUIRED);
        CHECK(Pkg.EventCount == Round + 1);
        CHECK(Pkg.EventCount == Round + 1 && Pkg.Events[Round] == PwrPolUsbSelectiveSuspendCompleted);
    }

    if (Failures)
        return 1;
    printf("PASS: the idle request reaches the bus, and each cancel completes it to the power policy\n");
    return 0;
}
'''

cc = pathlib.Path(args.cc).name
cxx = cc.replace('clang', 'clang++') if 'clang' in cc else cc.replace('gcc', 'g++').replace('cc', 'c++')
cxx = shutil.which(cxx) or shutil.which('c++')
with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'test.cpp'
    exe = pathlib.Path(tmp) / 'test'
    src.write_text(fixture)
    build = subprocess.run([cxx, '-std=c++11', '-Wall', '-Wno-unused-function', '-o', str(exe), str(src)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL: fixture did not compile')
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.exit(run.returncode)
