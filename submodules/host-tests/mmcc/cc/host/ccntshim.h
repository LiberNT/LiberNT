/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/cc/host/ccntshim.h
 * PURPOSE:     NT cache manager host-test compatibility definitions
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#ifdef MM_HOST_TEST
#include <mm/include/mm.h>
#endif
#include <cc/include/ccengine.h>
#include <pthread.h>
#include <setjmp.h>

#define NTAPI
#define PIN_WAIT 1
#define PIN_EXCLUSIVE 2
#define PIN_NO_READ 4
#define PIN_IF_BCB 8
#define MAP_WAIT 1
#define UNINITIALIZE_CACHE_MAPS 1
#define FO_RANDOM_ACCESS 0x800
#define FO_WRITE_THROUGH 0x00000010
#define BooleanFlagOn(F, SF) ((BOOLEAN)(((F) & (SF)) != 0))
#ifndef APC_LEVEL
#define APC_LEVEL 1
#endif
#ifdef MM_HOST_TEST
extern _Thread_local KIRQL MiHostIrql;
#define KeGetCurrentIrql() MiHostIrql
#else
#define KeGetCurrentIrql() 0
#endif
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_USER_BUFFER ((NTSTATUS)0xC00000E8)
#define KernelMode 0
#define NonPagedPool 0
#define IO_NO_INCREMENT 0
#define ASSERT CC_ASSERT
#define min(a, b) ((a) < (b) ? (a) : (b))
#define ROUND_UP(a, b) (((a) + (b) - 1) & ~((b) - 1))
#define max(a, b) ((a) > (b) ? (a) : (b))
#ifdef MACHINE_I386
#define ROUND_TO_PAGES(Size) ((ULONG)(((ULONG)(Size) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1)))
#else
#define ROUND_TO_PAGES(Size) (((ULONG64)(Size) + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1))
#endif
#define VACB_MAPPING_GRANULARITY CC_VIEW_SIZE
#define ReadNoFence64(p) __atomic_load_n((p), __ATOMIC_RELAXED)
#define CC_DISABLE_READ_AHEAD 0x00000002
#define SynchronizationEvent 1
#define NotificationEvent 0
#define InterlockedDecrement(p) __sync_sub_and_fetch((p), 1)

typedef LONG64 LONGLONG;
typedef union _LARGE_INTEGER { LONG64 QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _SECTION_OBJECT_POINTERS { PVOID DataSectionObject; PVOID SharedCacheMap; PVOID ImageSectionObject; } SECTION_OBJECT_POINTERS, *PSECTION_OBJECT_POINTERS;
typedef struct _CC_FILE_SIZES { LARGE_INTEGER AllocationSize; LARGE_INTEGER FileSize; LARGE_INTEGER ValidDataLength; } CC_FILE_SIZES, *PCC_FILE_SIZES;
typedef struct _DEVICE_OBJECT *PDEVICE_OBJECT;
typedef struct _VPB { PDEVICE_OBJECT DeviceObject; } VPB, *PVPB;
typedef struct _READ_AHEAD_PARAMETERS
{
    short NodeByteSize;
    ULONG Granularity;
    ULONG PipelinedRequestSize;
    ULONG ReadAheadGrowthPercentage;
} READ_AHEAD_PARAMETERS, *PREAD_AHEAD_PARAMETERS;
typedef VOID (*PQUERY_LOG_USAGE)(PVOID, USHORT *);
typedef struct _CC_ERROR_CALLBACK_CONTEXT { USHORT NodeByteSize; NTSTATUS ErrorCode; } CC_ERROR_CALLBACK_CONTEXT, *PCC_ERROR_CALLBACK_CONTEXT;
#define CACHE_MANAGER_CALLBACKS_EX_V1 1
#define STATUS_CC_NEEDS_CALLBACK_SECTION_DRAIN ((NTSTATUS)0xC000A008)
#define STATUS_PURGE_FAILED ((NTSTATUS)0xC0000435)
#define MAXLONGLONG 0x7fffffffffffffffLL
#define FO_TEMPORARY_FILE 0x00000020
#define KeAcquireSpinLock(l, i) CC_LOCK_ACQUIRE(l, i)
#define KeReleaseSpinLock(l, i) CC_LOCK_RELEASE(l, i)
#define KeAcquireSpinLockAtDpcLevel(l) CcHostLockAcquire(l)
#define KeReleaseSpinLockFromDpcLevel(l) CC_LOCK_RELEASE(l, 0)
typedef struct _FILE_OBJECT
{
    PSECTION_OBJECT_POINTERS SectionObjectPointer;
    PVOID PrivateCacheMap;
    ULONG Flags;
    LONG References;
    PVOID FsContext;
    PVPB Vpb;
    PDEVICE_OBJECT DeviceObject;
} FILE_OBJECT, *PFILE_OBJECT;
typedef VOID (NTAPI *PDIRTY_PAGE_ROUTINE)(PFILE_OBJECT, PLARGE_INTEGER, ULONG, PLARGE_INTEGER, PLARGE_INTEGER, PVOID, PVOID);
typedef struct _ETHREAD *PETHREAD;
typedef BOOLEAN (*PASYNC_READ_COMPLETION_CALLBACK)(PVOID);
typedef struct _CC_ASYNC_READ_CONTEXT
{
    PASYNC_READ_COMPLETION_CALLBACK CompletionRoutine;
    PVOID Context;
    struct _MDL *Mdl;
    signed char RequestorMode;
    ULONG NestingLevel;
} CC_ASYNC_READ_CONTEXT, *PCC_ASYNC_READ_CONTEXT;

typedef struct _WORK_QUEUE_ITEM
{
    VOID (*Routine)(PVOID);
    PVOID Context;
    struct _WORK_QUEUE_ITEM *Next;
} WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
enum { CriticalWorkQueue, DelayedWorkQueue };
#ifndef _Out_writes_bytes_
#define _Out_writes_bytes_(length)
#endif
#define ExInitializeWorkItem(Work, Function, Argument) do { (Work)->Routine = (Function); (Work)->Context = (Argument); } while (0)
VOID ExQueueWorkItem(WORK_QUEUE_ITEM *Item, ULONG Queue);
VOID ObReferenceObject(PVOID Object);
#ifdef MM_HOST_TEST
typedef struct _MI_CONTROL_AREA { PMI_SEGMENT Segment; PFILE_OBJECT FileObject; } MI_CONTROL_AREA, *PMI_CONTROL_AREA;
VOID MiDereferenceControlArea(PMI_CONTROL_AREA Control);
PMI_CONTROL_AREA MiReferenceDataControlArea(PSECTION_OBJECT_POINTERS Pointers);
NTSTATUS MiCreateDataControlArea(PFILE_OBJECT FileObject, ULONG64 Size, PMI_CONTROL_AREA *Control);
BOOLEAN CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags);
#define MmFlushForWrite 0
BOOLEAN MmFlushImageSection(PSECTION_OBJECT_POINTERS Pointers, ULONG Type);
BOOLEAN MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER NewFileSize);
BOOLEAN MiCanFileBeDeleted(PSECTION_OBJECT_POINTERS Pointers);
NTSTATUS MiWaitForMemory(NTSTATUS Status, PULONG Attempts);
#else
typedef struct _MI_CONTROL_AREA *PMI_CONTROL_AREA;
#endif
typedef struct _KEVENT { LONG State; PVOID Context; } KEVENT;
VOID KeInitializeEvent(KEVENT *Event, ULONG Type, BOOLEAN State);
typedef struct _CACHE_UNINITIALIZE_EVENT { struct _CACHE_UNINITIALIZE_EVENT *Next; KEVENT Event; } CACHE_UNINITIALIZE_EVENT, *PCACHE_UNINITIALIZE_EVENT;
typedef CC_LOCK KSPIN_LOCK;
typedef CC_RESOURCE ERESOURCE, *PERESOURCE;
typedef ULONG_PTR ERESOURCE_THREAD;
typedef VOID (*PFLUSH_TO_LSN)(PVOID, LARGE_INTEGER);
typedef struct _CACHE_MANAGER_CALLBACKS
{
    BOOLEAN (*AcquireForLazyWrite)(PVOID, BOOLEAN);
    VOID (*ReleaseFromLazyWrite)(PVOID);
    BOOLEAN (*AcquireForReadAhead)(PVOID, BOOLEAN);
    VOID (*ReleaseFromReadAhead)(PVOID);
} CACHE_MANAGER_CALLBACKS, *PCACHE_MANAGER_CALLBACKS;
typedef struct _CACHE_MANAGER_CALLBACK_FUNCTIONS
{
    BOOLEAN (*AcquireForLazyWriteEx)(PVOID, ULONG, PULONG);
    VOID (*ReleaseFromLazyWrite)(PVOID);
    BOOLEAN (*AcquireForReadAhead)(PVOID, BOOLEAN);
    VOID (*ReleaseFromReadAhead)(PVOID);
} CACHE_MANAGER_CALLBACK_FUNCTIONS, *PCACHE_MANAGER_CALLBACK_FUNCTIONS;
typedef struct _CACHE_MANAGER_CALLBACKS_EX
{
    USHORT Version;
    USHORT Size;
    CACHE_MANAGER_CALLBACK_FUNCTIONS Functions;
} CACHE_MANAGER_CALLBACKS_EX, *PCACHE_MANAGER_CALLBACKS_EX;
typedef struct _PUBLIC_BCB
{
    USHORT NodeTypeCode;
    USHORT NodeByteSize;
    ULONG MappedLength;
    LARGE_INTEGER MappedFileOffset;
} PUBLIC_BCB, *PPUBLIC_BCB;
typedef struct _IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define CcGetFileSizePointer(FO) ((PLARGE_INTEGER)((FO)->SectionObjectPointer->SharedCacheMap) + 1)

extern ULONG CcMapDataWait, CcMapDataNoWait, CcPinReadWait, CcPinReadNoWait, CcPinMappedDataCount;
extern ULONG CcFastReadNoWait, CcFastReadWait;

typedef struct _CC_HOST_PRCB
{
    ULONG CcCopyReadWait;
    ULONG CcCopyReadNoWait;
    ULONG CcCopyReadNoWaitMiss;
} CC_HOST_PRCB;

extern _Thread_local CC_HOST_PRCB CcHostPrcb;
#define KeGetCurrentPrcb() (&CcHostPrcb)

typedef struct _CC_HOST_EXCEPTION
{
    jmp_buf Jump;
    struct _CC_HOST_EXCEPTION *Previous;
    volatile NTSTATUS Status;
} CC_HOST_EXCEPTION;

extern _Thread_local CC_HOST_EXCEPTION *CcHostException;

#define _SEH2_TRY do { CC_HOST_EXCEPTION Exception = { .Previous = CcHostException }; \
    CcHostException = &Exception; if (setjmp(Exception.Jump) == 0)
#define _SEH2_EXCEPT(filter) else
#define _SEH2_GetExceptionCode() (Exception.Status)
#define _SEH2_END CcHostException = Exception.Previous; } while (0)
#define ExAllocatePoolWithTag(type, bytes, tag) malloc(bytes)
#define ExFreePoolWithTag(pointer, tag) free(pointer)

VOID KeDelayExecutionThread(ULONG Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval);
LONG KeSetEvent(KEVENT *Event, LONG Increment, BOOLEAN Wait);
VOID ObDereferenceObject(PVOID Object);
NTSTATUS MiPagingIo(PFILE_OBJECT File, ULONG64 Offset, ULONG Length, PVOID Buffer, BOOLEAN Write, PULONG Transferred);

BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait);
BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait);
NTSTATUS ExInitializeResourceLite(PERESOURCE Resource);
NTSTATUS ExDeleteResourceLite(PERESOURCE Resource);
VOID ExReleaseResourceLite(PERESOURCE Resource);
VOID ExReleaseResourceForThreadLite(PERESOURCE Resource, ERESOURCE_THREAD Thread);
VOID ExSetResourceOwnerPointer(PERESOURCE Resource, PVOID Owner);
_Noreturn VOID ExRaiseStatus(NTSTATUS Status);

BOOLEAN CcMapData(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags, PVOID *Bcb, PVOID *Buffer);
BOOLEAN CcPinRead(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags, PVOID *Bcb, PVOID *Buffer);
BOOLEAN CcPinMappedData(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags, PVOID *Bcb);
VOID CcUnpinData(PVOID Bcb);
VOID CcSetDirtyPinnedData(PVOID Bcb, PLARGE_INTEGER Lsn);
BOOLEAN CcCopyRead(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer,
                   PIO_STATUS_BLOCK IoStatus);
BOOLEAN CcAsyncCopyRead(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer,
                        PIO_STATUS_BLOCK IoStatus, PETHREAD IoIssuerThread, PCC_ASYNC_READ_CONTEXT Context);
BOOLEAN CcCopyWrite(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer);
BOOLEAN CcCanIWrite(PFILE_OBJECT File, ULONG BytesToWrite, BOOLEAN Wait, UCHAR Retrying);
BOOLEAN CcZeroData(PFILE_OBJECT File, PLARGE_INTEGER Start, PLARGE_INTEGER End, BOOLEAN Wait);
ULONG CcGetCachedDirtyPageCountForFile(PSECTION_OBJECT_POINTERS Pointers);
VOID CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK IoStatus);
VOID CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes, BOOLEAN PinAccess,
                          PCACHE_MANAGER_CALLBACKS Callbacks, PVOID LazyWriteContext);
BOOLEAN CcUninitializeCacheMap(PFILE_OBJECT FileObject, PLARGE_INTEGER TruncateSize, PCACHE_UNINITIALIZE_EVENT UninitializeEvent);
VOID CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes);
NTSTATUS CcSetFileSizesEx(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes);
