/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Model FastFAT flush and orderly removal I/O boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <setjmp.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *PVOID, *PDEVICE_OBJECT, *PCCB, *PETHREAD;
typedef int BOOLEAN, TYPE_OF_OPEN, FAT_FLUSH_TYPE, KEVENT;
typedef struct { int Flags; } Flags, *PIRP_CONTEXT, *PFILE_OBJECT;
typedef struct fcb { int FcbState, FcbCondition; struct fcb *ParentDcb; NTSTATUS FlushStatus; } FCB, *PFCB;
typedef struct { int VcbState, VcbCondition; PDEVICE_OBJECT TargetDeviceObject; } VCB, *PVCB;
typedef struct { PFILE_OBJECT FileObject; int MinorFunction; } Stack, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; } IoStatus; struct { struct { PETHREAD Thread; } Overlay; } Tail;
                 Stack stack; int PendingReturned; } IRP, *PIRP;

#define IN
#define NTAPI
#define _SEH2_VOLATILE volatile

typedef struct host_seh_frame HOST_SEH_FRAME;
struct host_seh_frame {
    jmp_buf Jump;
    HOST_SEH_FRAME *Parent;
    volatile NTSTATUS Code;
    volatile int Abnormal;
    volatile int Handled;
};
static HOST_SEH_FRAME *host_seh_top;
static void host_seh_enter(HOST_SEH_FRAME *frame)
{
    frame->Parent = host_seh_top;
    frame->Code = 0;
    frame->Abnormal = 0;
    frame->Handled = 0;
    host_seh_top = frame;
}
static _Noreturn void host_seh_raise(NTSTATUS code)
{
    HOST_SEH_FRAME *frame = host_seh_top;
    if (!frame) abort();
    frame->Code = code;
    frame->Abnormal = 1;
    longjmp(frame->Jump, 1);
}
static _Noreturn void host_seh_propagate(HOST_SEH_FRAME *frame)
{
    HOST_SEH_FRAME *parent = frame->Parent;
    if (!parent) abort();
    parent->Code = frame->Code;
    parent->Abnormal = 1;
    longjmp(parent->Jump, 1);
}

/* PSEH needs the NT exception dispatcher or target-specific frame assembly;
 * these host tests use ISO setjmp/longjmp for synchronous raise-and-unwind. */
#define _SEH2_TRY \
    do { \
        __label__ _seh_end_try; \
        HOST_SEH_FRAME _seh_frame; \
        host_seh_enter(&_seh_frame); \
        if (0) goto _seh_end_try; \
        if (setjmp(_seh_frame.Jump) == 0) \
        {
#define _SEH2_LEAVE goto _seh_end_try
#define _SEH2_FINALLY \
        } \
        _seh_end_try:; \
        host_seh_top = _seh_frame.Parent; \
        {
#define _SEH2_EXCEPT(...) \
        } \
        _seh_end_try:; \
        host_seh_top = _seh_frame.Parent; \
        if (_seh_frame.Abnormal && ((__VA_ARGS__) == EXCEPTION_EXECUTE_HANDLER)) { \
            _seh_frame.Handled = 1;
#define _SEH2_END \
        } \
        if (_seh_frame.Abnormal && !_seh_frame.Handled) \
            host_seh_propagate(&_seh_frame); \
    } while (0)
#define _SEH2_GetExceptionCode() ((NTSTATUS)_seh_frame.Code)
#define _SEH2_AbnormalTermination() ((int)_seh_frame.Abnormal)
#define PAGED_CODE() ((void)0)
#define DebugTrace(...) ((void)0)
#define DebugUnwind(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define TRUE 1
#define FALSE 0
#define FlagOn(v,f) ((v) & (f))
#define ClearFlag(v,f) ((v) &= ~(f))
#define SetFlag(v,f) ((v) |= (f))
#define FatInterlockedSetFlag(v,f) SetFlag(v,f)
#define FatInterlockedClearFlag(v,f) ClearFlag(v,f)
enum { STATUS_SUCCESS=0, STATUS_PENDING=259, STATUS_INVALID_DEVICE_REQUEST=-1,
       MediaError=-2, DirectoryError=-3, Busy=-4 };
#define STATUS_DATATYPE_MISALIGNMENT ((NTSTATUS)(int32_t)0x80000002)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)(int32_t)0xc0000005)
#define STATUS_ILLEGAL_INSTRUCTION ((NTSTATUS)(int32_t)0xc000001d)
#define STATUS_INSTRUCTION_MISALIGNMENT ((NTSTATUS)(int32_t)0xc00000aa)
enum { EXCEPTION_CONTINUE_SEARCH=0, EXCEPTION_EXECUTE_HANDLER=1,
       EXCEPTION_CONTINUE_EXECUTION=-1 };
static int FsRtlIsNtstatusExpected(NTSTATUS status)
{
    return status != STATUS_DATATYPE_MISALIGNMENT &&
           status != STATUS_ACCESS_VIOLATION &&
           status != STATUS_ILLEGAL_INSTRUCTION &&
           status != STATUS_INSTRUCTION_MISALIGNMENT;
}
enum { FCB_STATE_FLUSH_FAT=1, FcbGood, FAT_NTC_ROOT_DCB, VcbBad };
enum { VCB_STATE_FLAG_VOLUME_DIRTY=1, VCB_STATE_FLAG_MOUNTED_DIRTY=2,
       VCB_STATE_FLAG_REMOVABLE_MEDIA=4, VCB_STATE_FLAG_BOOT_OR_PAGING_FILE=8 };
enum { IRP_CONTEXT_FLAG_WAIT=1, IRP_CONTEXT_FLAG_WRITE_THROUGH=2, FO_FILE_SIZE_CHANGED=1 };
enum { NoFlush, Flush, FlushAndInvalidate, FlushWithoutPurge };
enum { VirtualVolumeFile, EaFile, DirectoryFile, UserFileOpen, UserDirectoryOpen, UserVolumeOpen };
enum { IRP_MN_FLUSH_DATA_ONLY=1, IRP_MN_FLUSH_NO_SYNC=2 };
#define NTDDI_VERSION 1
#define NTDDI_WIN8 1

static NTSTATUS software_status, device_status, lower_status, completion_status;
static int software_calls, device_calls, lower_calls, completions, marks, ejects, vcb_locks;
static int pool_frees;
static PVOID last_pool_free;
static PIRP top_level_irp;
static VCB volume;
static Flags context = {IRP_CONTEXT_FLAG_WAIT};
static IRP request;

#define FatFlushVolume(...) (software_calls++, software_status)
#define FatHijackIrpAndFlushDevice(...) (device_calls++, device_status)
#define FatFlushDevice(...) (device_calls++, device_status)
#define FatMarkVolume(...) (++marks)
#define FatToggleMediaEjectDisable(...) (++ejects)
#define KeCancelTimer(...) 0
#define KeRemoveQueueDpc(...) 0
#define FatAcquireExclusiveVcb(...) (++vcb_locks)
#define FatReleaseVcb(...) (--vcb_locks)
#define FSRTL_FSP_TOP_LEVEL_IRP ((ULONG_PTR)1)
#define IoSetTopLevelIrp(irp) (top_level_irp = (PIRP)(irp))
#define ExFreePool(p) (++pool_frees, last_pool_free = (PVOID)(p))
#define IoCopyCurrentIrpStackLocationToNext(...) ((void)0)
static void FatCompleteRequest(PIRP_CONTEXT ctx, PIRP irp, NTSTATUS status)
{
    (void)ctx;
    if (irp) { ++completions; irp->IoStatus.Status = status; }
}
static void reset(void)
{
    volume.VcbState = VCB_STATE_FLAG_VOLUME_DIRTY | VCB_STATE_FLAG_REMOVABLE_MEDIA;
    software_status = device_status = lower_status = completion_status = 0;
    software_calls = device_calls = lower_calls = completions = marks = ejects = vcb_locks = 0;
    pool_frees = 0;
    last_pool_free = NULL;
    top_level_irp = NULL;
    request = (IRP){0};
}
