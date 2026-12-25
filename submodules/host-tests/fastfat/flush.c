/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve flush failures, retry allocation writes and gate clean volume transitions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "fixture.h"

static int open_type, fat_calls;
static NTSTATUS fat_status, volume_exception;
static FCB file, parent;
static Flags file_object;
#define FatDiskAccountingEnabled 0
#define IoIsSystemThread(...) 0
#define PsGetCurrentThread() NULL
#define PsUpdateDiskCounters(...) ((void)0)
#define IoGetCurrentIrpStackLocation(i) (&(i)->stack)
#define FatDecodeFileObject(o,v,f,c) (*(v)=&volume, *(f)=&file, *(c)=NULL, open_type)
#define FatFsdPostRequest(...) STATUS_PENDING
#define FatAcquireExclusiveFcb(...) TRUE
#define FatReleaseFcb(...) ((void)0)
#define FatVerifyFcb(...) ((void)0)
#define FatResetExceptionState(...) ((void)0)
#define FatUpdateDirentFromFcb(...) ((void)0)
#define FatFlushFile(ctx,f,t) ((f)->FlushStatus)
#define FatFlushFat(...) (fat_calls++, fat_status)
#define FatUnpinRepinnedBcbs(...) ((void)0)
#define NodeType(f) FAT_NTC_ROOT_DCB
#define FatBugCheck(...) abort()
#define IoMarkIrpPending(...) ((void)0)
#define IoSetCompletionRoutine(i,r,c,a,b,d) (completion_status=(NTSTATUS)(c))
#define ULongToPtr(s) (s)
static NTSTATUS flush_volume(void)
{
    ++software_calls;
    if (volume_exception)
        host_seh_raise(volume_exception);
    return software_status;
}
static NTSTATUS dispatch(PIRP irp);
#define IoCallDriver(d,i) dispatch(i)
#undef FatFlushVolume
#define FatFlushVolume(...) flush_volume()
#include "driver.inc"
static NTSTATUS dispatch(PIRP irp)
{
    ++lower_calls;
    irp->IoStatus.Status = lower_status;
    FatFlushCompletionRoutine(NULL, irp, (void *)(intptr_t)completion_status);
    ++completions;
    return lower_status;
}
static NTSTATUS flush(int type)
{
    open_type = type;
    request.stack.FileObject = &file_object;
    NTSTATUS status = FatCommonFlushBuffers(&context, &request);
    assert(status == request.IoStatus.Status && vcb_locks == 0);
    return status;
}
static NTSTATUS flush_catching(int type)
{
    static volatile NTSTATUS caught;
    caught = 0;
    _SEH2_TRY {
        (void)flush(type);
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught = _SEH2_GetExceptionCode();
    } _SEH2_END;
    return caught;
}
int main(void)
{
    reset();
    parent.FcbCondition = FcbGood;
    file.ParentDcb = &parent;
    file.FcbState = FCB_STATE_FLUSH_FAT;
    parent.FlushStatus = DirectoryError;
    assert(flush(UserFileOpen) == DirectoryError);
    assert(fat_calls == 1 && completions == 1);
    lower_status = MediaError;
    assert(flush(UserFileOpen) == DirectoryError);
    lower_status = 0;

    parent.FlushStatus = 0;
    file.FcbState = FCB_STATE_FLUSH_FAT;
    fat_status = MediaError;
    assert(flush(UserFileOpen) == MediaError && file.FcbState == FCB_STATE_FLUSH_FAT);
    fat_status = 0;
    assert(flush(UserFileOpen) == 0 && file.FcbState == 0);
    assert(fat_calls == 3 && completions == 4);

    reset();
    software_status = DirectoryError;
    assert(flush(UserVolumeOpen) == DirectoryError && marks == 0 && ejects == 0);
    software_status = 0;
    device_status = lower_status = MediaError;
    assert(flush(UserVolumeOpen) == MediaError && marks == 0 && ejects == 0);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    device_status = lower_status = 0;
    assert(flush(UserVolumeOpen) == 0 && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    assert(software_calls == 3 && device_calls + lower_calls == 3 && completions == 3);

    reset();
    request.stack.MinorFunction = IRP_MN_FLUSH_NO_SYNC;
    assert(flush(UserVolumeOpen) == 0 && software_calls == 1);
    assert(!device_calls && !lower_calls && !marks && !ejects && completions == 1);

    reset();
    volume_exception = STATUS_ACCESS_VIOLATION;
    assert(flush_catching(UserVolumeOpen) == STATUS_ACCESS_VIOLATION);
    assert(software_calls == 1 && !vcb_locks);
    assert(!device_calls && !lower_calls && !completions);
    return 0;
}
