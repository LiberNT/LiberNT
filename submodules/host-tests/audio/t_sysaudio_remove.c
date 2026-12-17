/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     sysaudio compares a removed interface's name outside the list spin lock and unlinks under its mutex
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/sysaudio/deviface.c"
#include "drivers/wdm/audio/sysaudio/main.c"
#include <hostrt.h>

static SYSAUDIODEVEXT Extension;
static int SpinHeld, MutexHeld, ComparedUnderSpin, UnlinkedWithoutMutex, Closed;

KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    SpinHeld++;
    return PASSIVE_LEVEL;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    SpinHeld--;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    if (Object == &Extension.DeviceStateLock)
    {
        MutexHeld++;
        Extension.DeviceStateLock.OwnerThread = KeGetCurrentThread();
    }
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    MutexHeld--;
    Mutex->OwnerThread = NULL;
    return 0;
}

PLIST_ENTRY FASTCALL ExfInterlockedRemoveHeadList(PLIST_ENTRY ListHead, PKSPIN_LOCK Lock)
{
    if (IsListEmpty(ListHead))
        return NULL;
    if (!MutexHeld)
        UnlinkedWithoutMutex++;
    return RemoveHeadList(ListHead);
}

PLIST_ENTRY NTAPI ExInterlockedRemoveHeadList(PLIST_ENTRY ListHead, PKSPIN_LOCK Lock)
{
    return ExfInterlockedRemoveHeadList(ListHead, Lock);
}

BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING String1, PCUNICODE_STRING String2, BOOLEAN CaseInSensitive)
{
    if (SpinHeld)
        ComparedUnderSpin++;
    return String1->Length == String2->Length && !_wcsnicmp(String1->Buffer, String2->Buffer, String1->Length / sizeof(WCHAR));
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    Closed++;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return 0;
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotificationEx(PVOID NotificationEntry)
{
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING UnicodeString)
{
}

VOID NTAPI ExFreePool(PVOID P)
{
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
}

static VOID Name(PUNICODE_STRING String, PWCHAR Text)
{
    String->Buffer = Text;
    String->Length = String->MaximumLength = (USHORT)(wcslen(Text) * sizeof(WCHAR));
}

int main(void)
{
    static WCHAR First[] = L"\\??\\HDAUDIO#FUNC_01#1&WAVE";
    static WCHAR Second[] = L"\\??\\HDAUDIO#FUNC_01#2&WAVE";
    static WCHAR Asked[] = L"\\??\\hdaudio#func_01#2&wave";
    static KSAUDIO_DEVICE_ENTRY A, B;
    static FILE_OBJECT FileA, FileB;
    static DEVICE_OBJECT Device;
    static IRP Irp;
    UNICODE_STRING Removed;

    Device.DeviceExtension = &Extension;
    InitializeListHead(&Extension.KsAudioDeviceList);
    InitializeListHead(&Extension.RemovedKsAudioDeviceList);
    Name(&A.DeviceName, First);
    Name(&B.DeviceName, Second);
    A.Handle = (HANDLE)1;
    A.FileObject = &FileA;
    B.Handle = (HANDLE)2;
    B.FileObject = &FileB;
    InsertTailList(&Extension.KsAudioDeviceList, &A.Entry);
    InsertTailList(&Extension.KsAudioDeviceList, &B.Entry);
    Extension.NumberOfKsAudioDevices = 2;
    Name(&Removed, Asked);
    RemoveAudioDevice(&Device, &Removed);
    HOST_CHECK_MSG(ComparedUnderSpin == 0, "interface names were compared while the device list spin lock was held");
    HOST_CHECK_MSG(B.Removed && Closed == 1 && Extension.NumberOfKsAudioDevices == 1 &&
                   Extension.KsAudioDeviceList.Flink == &A.Entry && Extension.RemovedKsAudioDeviceList.Flink == &B.Entry,
                   "the device named by the notification was not moved to the removed list and closed");
    SysAudio_Shutdown(&Device, &Irp);
    HOST_CHECK_MSG(UnlinkedWithoutMutex == 0, "shutdown took a device off the list without holding DeviceStateLock");
    HOST_CHECK_MSG(IsListEmpty(&Extension.KsAudioDeviceList) && A.Removed && Closed == 2 && MutexHeld == 0,
                   "shutdown did not close every listed device and give the lock back");
    return HOST_CHECK_DONE();
}
