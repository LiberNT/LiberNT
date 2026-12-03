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
#define _SEH2_VOLATILE
#define _SEH2_TRY do
#define _SEH2_LEAVE break
#define _SEH2_FINALLY while (0);
#define _SEH2_EXCEPT(...) while (0); if (0)
#define _SEH2_END
#define _SEH2_AbnormalTermination() 0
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
enum { STATUS_SUCCESS=0, STATUS_PENDING=259, STATUS_INVALID_DEVICE_REQUEST=-1,
       MediaError=-2, DirectoryError=-3, Busy=-4 };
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
    request = (IRP){0};
}
