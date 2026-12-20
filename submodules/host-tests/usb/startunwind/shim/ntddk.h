/* Host-native minimal kernel-type shim for compiling usbxhci.c outside the
 * kernel. Provides only what the driver translation unit uses. */
#ifndef HOSTSHIM_NTDDK_H
#define HOSTSHIM_NTDDK_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define NTAPI
#define __stdcall
#define __cdecl
#define FASTCALL
#define FORCEINLINE static inline
#define DDKAPI
#define IN
#define OUT
#define OPTIONAL
#define CONST const
#define VOID void
typedef void *PVOID;
typedef void *LPVOID;
typedef char CHAR;
typedef char *PCHAR, *PCH;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, *PLONG;
typedef long long LONGLONG, *PLONGLONG;
typedef uint64_t ULONG64, *PULONG64;
typedef int64_t LONG64;
typedef unsigned long long ULONGLONG, *PULONGLONG;
typedef int BOOL;
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef wchar_t WCHAR, *PWCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;
typedef char *PSTR;
typedef const char *PCSTR;
typedef size_t SIZE_T, *PSIZE_T;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef ULONG_PTR DWORD_PTR;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef int32_t NTSTATUS;
typedef void *HANDLE, **PHANDLE;
typedef HANDLE USB_CHANGE_REGISTRATION_HANDLE;
typedef PVOID USBD_HANDLE;
typedef ULONG ACCESS_MASK;
typedef ULONG_PTR KAFFINITY;
typedef UCHAR KIRQL, *PKIRQL;
typedef UCHAR KPROCESSOR_MODE;
typedef ULONG_PTR KSPIN_LOCK, *PKSPIN_LOCK;
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef NULL
#define NULL ((void*)0)
#endif
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024L)
#define STATUS_REVISION_MISMATCH ((NTSTATUS)0xC0000059L)
#define MAXULONG 0xFFFFFFFF

#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define HIGH_LEVEL 31

typedef union _LARGE_INTEGER {
    struct { ULONG LowPart; LONG HighPart; } u;
    int64_t QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;
typedef union _ULARGE_INTEGER {
    struct { ULONG LowPart; ULONG HighPart; } u;
    uint64_t QuadPart;
} ULARGE_INTEGER, *PULARGE_INTEGER;
typedef LARGE_INTEGER PHYSICAL_ADDRESS;
typedef PHYSICAL_ADDRESS *PPHYSICAL_ADDRESS;

typedef struct _UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWCHAR Buffer;
} UNICODE_STRING, *PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), (PWCHAR)(s) }

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

FORCEINLINE VOID InitializeListHead(PLIST_ENTRY ListHead) { ListHead->Flink = ListHead->Blink = ListHead; }
FORCEINLINE int IsListEmpty(const LIST_ENTRY *ListHead) { return ListHead->Flink == ListHead; }
FORCEINLINE PLIST_ENTRY RemoveHeadList(PLIST_ENTRY ListHead) {
    PLIST_ENTRY Entry = ListHead->Flink;
    ListHead->Flink = Entry->Flink;
    Entry->Flink->Blink = ListHead;
    return Entry;
}
FORCEINLINE VOID InsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry) {
    Entry->Flink = ListHead;
    Entry->Blink = ListHead->Blink;
    ListHead->Blink->Flink = Entry;
    ListHead->Blink = Entry;
}
FORCEINLINE VOID InsertHeadList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry) {
    Entry->Flink = ListHead->Flink;
    Entry->Blink = ListHead;
    ListHead->Flink->Blink = Entry;
    ListHead->Flink = Entry;
}
FORCEINLINE BOOLEAN RemoveEntryList(PLIST_ENTRY Entry) {
    PLIST_ENTRY OldFlink = Entry->Flink, OldBlink = Entry->Blink;
    OldFlink->Blink = OldBlink;
    OldBlink->Flink = OldFlink;
    return Entry == Entry->Flink;
}
#define CONTAINING_RECORD(address, type, field) ((type *)((char*)(address) - offsetof(type, field)))

typedef struct _KEVENT {
    int Type;
    int Signaled;
} KEVENT, *PKEVENT;
typedef enum _EVENT_TYPE { NotificationEvent, SynchronizationEvent } EVENT_TYPE;
typedef struct _KDPC {
    void *Routine;
    void *Context;
    int Queued;
} KDPC, *PKDPC;
typedef struct _KTIMER {
    int Type;
    int Signaled;
} KTIMER, *PKTIMER;
typedef enum _TIMER_TYPE { NotificationTimer, SynchronizationTimer } TIMER_TYPE;

typedef struct _DEVICE_OBJECT *PDEVICE_OBJECT;
typedef struct _DRIVER_OBJECT *PDRIVER_OBJECT;
typedef PVOID PIRP;
typedef PVOID PMDL;
typedef PVOID PIO_STACK_LOCATION;
typedef struct _IO_WORKITEM *PIO_WORKITEM;

typedef enum _POOL_TYPE {
    NonPagedPool, PagedPool, NonPagedPoolNx, PagedPoolNx
} POOL_TYPE;
typedef enum _MEMORY_CACHING_TYPE {
    MmNonCached = 0, MmCached = 1, MmWriteCombined = 2
} MEMORY_CACHING_TYPE;

#define KernelMode 0
#define Executive 0
#define IO_NO_INCREMENT 0

typedef enum _KINTERRUPT_MODE { LevelSensitive, Latched } KINTERRUPT_MODE;

typedef struct _OBJECT_ATTRIBUTES {
    ULONG Length;
    HANDLE RootDirectory;
    PUNICODE_STRING ObjectName;
    ULONG Attributes;
    PVOID SecurityDescriptor;
    PVOID SecurityQualityOfService;
} OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;
#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_KERNEL_HANDLE 0x200
#define InitializeObjectAttributes(p, n, a, r, s) do { \
    (p)->Length = sizeof(OBJECT_ATTRIBUTES); (p)->RootDirectory = r; \
    (p)->Attributes = a; (p)->ObjectName = n; \
    (p)->SecurityDescriptor = s; (p)->SecurityQualityOfService = NULL; } while (0)

typedef struct _KEY_VALUE_PARTIAL_INFORMATION {
    ULONG TitleIndex;
    ULONG Type;
    ULONG DataLength;
    UCHAR Data[1];
} KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
#define KeyValuePartialInformation 2
#define REG_BINARY 3
#define REG_DWORD 4
#define KEY_QUERY_VALUE 1
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define ARRAYSIZE(a) RTL_NUMBER_OF(a)

#define PAGE_SIZE 4096
#define PAGE_SHIFT 12L

typedef struct _GUID {
    ULONG Data1;
    USHORT Data2;
    USHORT Data3;
    UCHAR Data4[8];
} GUID, *LPGUID;
typedef const GUID *LPCGUID;
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
    static const GUID name = { l, w1, w2, { b1, b2, b3, b4, b5, b6, b7, b8 } }
#ifndef EXTERN_C
#define EXTERN_C
#endif
#ifndef __declspec
#define __declspec(x)
#endif

/* SAL annotations as no-ops */
#define ANYSIZE_ARRAY 1
#define _In_
#define _Inout_
#define _Out_
#define _Out_opt_
#define _In_opt_
#define _In_reads_(x)
#define _In_reads_bytes_(x)
#define _Inout_opt_
#define _IRQL_requires_same_
#define _IRQL_requires_max_(x)
#define _IRQL_requires_min_(x)
#define _IRQL_saves_
#define _IRQL_raises_(x)
#define _IRQL_requires_(x)
#define _IRQL_restores_
#define _Requires_lock_not_held_(x)
#define _Requires_lock_held_(x)
#define _Acquires_lock_(x)
#define _Releases_lock_(x)
#define _Field_size_bytes_(x)
#define _Field_size_(x)
#define _Field_size_opt_(x)
#define _Field_size_bytes_opt_(x)
#define _Field_size_bytes_part_(x, y)
#define _Field_range_(x, y)
#define _Unreferenced_parameter_
#define _Use_decl_annotations_
#define _Outptr_
#define _Outptr_opt_
#define _Outptr_result_bytebuffer_(x)
#define _Outptr_result_bytebuffer_maybenull_(x)
#define _Outptr_result_buffer_maybenull_(x)
#define _Outptr_result_maybenull_
#define _Function_class_(x)
#define _Success_(x)
#define _Must_inspect_result_
#define _Post_satisfies_(x)
#define _Pre_satisfies_(x)
#define _When_(x, y)
#define _Reserved_
#define _Inout_updates_bytes_(x)
#define _Inout_updates_(x)
#define _Inout_updates_all_(x)
#define _Inout_updates_all_opt_(x)
#define _Inout_updates_bytes_to_(x, y)
#define _Out_writes_bytes_(x)
#define _Out_writes_(x)
#define _Out_writes_bytes_to_(x, y)
#define _Out_writes_bytes_to_opt_(x, y)
#define _Out_writes_to_(x, y)
#define _Out_writes_to_opt_(x, y)
#define _Ret_maybenull_
#define _Pre_valid_
#define _Post_invalid_
#define _At_(x, y)
#define _Deref_out_range_(x, y)
#define _In_range_(x, y)
#define DECLSPEC_ALIGN(x) __attribute__((aligned(x)))
#define HOST_CASSERT_JOIN2(a, b) a##b
#define HOST_CASSERT_JOIN(a, b) HOST_CASSERT_JOIN2(a, b)
#ifdef HOSTSHIM_NO_CASSERT
#define C_ASSERT(x)
#else
#define C_ASSERT(x) typedef char HOST_CASSERT_JOIN(host_c_assert_, __LINE__)[(x) ? 1 : -1]
#endif
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define FIELD_OFFSET(t, f) offsetof(t, f)

typedef void (*PINTERFACE_REFERENCE)(PVOID);
typedef void (*PINTERFACE_DEREFERENCE)(PVOID);
typedef struct _INTERFACE {
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PINTERFACE_REFERENCE InterfaceReference;
    PINTERFACE_DEREFERENCE InterfaceDereference;
} INTERFACE, *PINTERFACE;

/* interlocked intrinsics mapped to gcc atomics */
#define InterlockedIncrement(p) __sync_add_and_fetch((volatile LONG*)(p), 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch((volatile LONG*)(p), 1)
#define InterlockedExchange(p, v) __sync_lock_test_and_set((volatile LONG*)(p), (LONG)(v))
#define InterlockedCompareExchange(p, n, c) __sync_val_compare_and_swap((volatile LONG*)(p), (LONG)(c), (LONG)(n))
#define InterlockedOr(p, v) __sync_fetch_and_or((volatile LONG*)(p), (LONG)(v))
#define InterlockedAnd(p, v) __sync_fetch_and_and((volatile LONG*)(p), (LONG)(v))
#define InterlockedBitTestAndSet(p, b) ((__sync_fetch_and_or((volatile LONG*)(p), (1L << (b))) & (1L << (b))) ? 1 : 0)
#define InterlockedBitTestAndReset(p, b) ((__sync_fetch_and_and((volatile LONG*)(p), ~(1L << (b))) & (1L << (b))) ? 1 : 0)
#define YieldProcessor() do {} while (0)

#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#ifndef IsEqualGUID
#define IsEqualGUID(a, b) (memcmp((a), (b), sizeof(GUID)) == 0)
#endif

#define READ_REGISTER_ULONG(r) (*(volatile ULONG *)(r))
#define WRITE_REGISTER_ULONG(r, v) (*(volatile ULONG *)(r) = (v))
#define READ_REGISTER_UCHAR(r) (*(volatile UCHAR *)(r))
#define WRITE_REGISTER_UCHAR(r, v) (*(volatile UCHAR *)(r) = (v))
#define READ_REGISTER_USHORT(r) (*(volatile USHORT *)(r))
#define WRITE_REGISTER_USHORT(r, v) (*(volatile USHORT *)(r) = (v))

/* memory functions */
#define RtlCopyMemory(d, s, n) memcpy(d, s, n)
#define RtlZeroMemory(d, n) memset(d, 0, n)
#define RtlFillMemory(d, n, c) memset(d, c, n)
#define RtlMoveMemory(d, s, n) memmove(d, s, n)
#define RtlEqualMemory(a, b, n) (memcmp(a, b, n) == 0)

/* structures the driver dereferences */
typedef VOID (NTAPI *PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);
struct _DRIVER_OBJECT {
    short Type;
    short Size;
    PDEVICE_OBJECT DeviceObject;
    ULONG Flags;
    PVOID DriverStart;
    ULONG DriverSize;
    PVOID DriverSection;
    PVOID DriverExtension;
    UNICODE_STRING DriverName;
    PUNICODE_STRING HardwareDatabase;
    PVOID FastIoDispatch;
    PVOID DriverInit;
    PVOID DriverStartIo;
    PDRIVER_UNLOAD DriverUnload;
    PVOID MajorFunction[28];
};
struct _DEVICE_OBJECT {
    short Type;
    USHORT Size;
    LONG ReferenceCount;
    PDRIVER_OBJECT DriverObject;
    struct _DEVICE_OBJECT *NextDevice;
    struct _DEVICE_OBJECT *AttachedDevice;
    PIRP CurrentIrp;
    ULONG Flags;
    ULONG Characteristics;
    PVOID DeviceExtension;
    ULONG DeviceType;
    char StackSize;
};

typedef struct _WORK_QUEUE_ITEM {
    LIST_ENTRY List;
    PVOID WorkerRoutine;
    PVOID Parameter;
} WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
typedef enum _WORK_QUEUE_TYPE { CriticalWorkQueue, DelayedWorkQueue, HyperCriticalWorkQueue } WORK_QUEUE_TYPE;

typedef struct _CALLBACK_OBJECT *PCALLBACK_OBJECT;
#define STATUS_TIMEOUT ((NTSTATUS)0x00000102L)
#define PCI_CAPABILITY_ID_MSI 0x05
#define PCI_CAPABILITY_ID_MSIX 0x11
#define CM_RESOURCE_INTERRUPT_MESSAGE 0x4
#define ALL_PROCESSOR_GROUPS 0xFFFF
#define _In_z_
#define _Printf_format_string_
#define _In_count_(x)
#define _Outptr_result_buffer_(x)

/* kernel API prototypes: implementations live in the harness */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE, SIZE_T, ULONG);
PVOID NTAPI ExAllocatePoolZero(POOL_TYPE, SIZE_T, ULONG);
VOID NTAPI ExFreePoolWithTag(PVOID, ULONG);
NTSTATUS NTAPI ExCreateCallback(PVOID*, POBJECT_ATTRIBUTES, BOOLEAN, BOOLEAN);
VOID NTAPI ObfDereferenceObject(PVOID);
ULONG NTAPI ExSetTimerResolution(ULONG, BOOLEAN);
VOID NTAPI ExInitializeWorkItem(PVOID, PVOID, PVOID);
VOID NTAPI ExQueueWorkItem(PVOID, WORK_QUEUE_TYPE);
VOID NTAPI ExNotifyCallback(PVOID, PVOID, PVOID);
PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T, PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, MEMORY_CACHING_TYPE);
VOID NTAPI MmFreeContiguousMemory(PVOID);
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID);
BOOLEAN NTAPI MmIsAddressValid(PVOID);
KIRQL NTAPI KeGetCurrentIrql(VOID);
VOID NTAPI KeRaiseIrql(KIRQL, PKIRQL);
VOID NTAPI KeLowerIrql(KIRQL);
VOID NTAPI KeAcquireSpinLock(PKSPIN_LOCK, PKIRQL);
VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK, KIRQL);
VOID NTAPI KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK);
VOID NTAPI KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK);
VOID NTAPI KeInitializeSpinLock(PKSPIN_LOCK);
VOID NTAPI KeInitializeEvent(PKEVENT, EVENT_TYPE, BOOLEAN);
VOID NTAPI KeClearEvent(PKEVENT);
LONG NTAPI KeSetEvent(PKEVENT, LONG, BOOLEAN);
LONG NTAPI KeReadStateEvent(PKEVENT);
NTSTATUS NTAPI KeWaitForSingleObject(PVOID, int, KPROCESSOR_MODE, BOOLEAN, PLARGE_INTEGER);
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE, BOOLEAN, PLARGE_INTEGER);
VOID NTAPI KeStallExecutionProcessor(ULONG);
VOID NTAPI KeInitializeDpc(PKDPC, PVOID, PVOID);
BOOLEAN NTAPI KeInsertQueueDpc(PKDPC, PVOID, PVOID);
BOOLEAN NTAPI KeRemoveQueueDpc(PKDPC);
VOID NTAPI KeFlushQueuedDpcs(VOID);
VOID NTAPI KeInitializeTimerEx(PKTIMER, TIMER_TYPE);
BOOLEAN NTAPI KeSetTimer(PKTIMER, LARGE_INTEGER, PKDPC);
BOOLEAN NTAPI KeCancelTimer(PKTIMER);
VOID NTAPI KeMemoryBarrier(VOID);
ULONG NTAPI KeQueryMaximumProcessorCountEx(USHORT);
ULONG NTAPI KeGetCurrentProcessorNumberEx(PVOID);
LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER);
NTSTATUS NTAPI ZwOpenKey(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
NTSTATUS NTAPI ZwClose(HANDLE);
NTSTATUS NTAPI ZwQueryValueKey(HANDLE, PUNICODE_STRING, int, PVOID, ULONG, PULONG);

#endif
