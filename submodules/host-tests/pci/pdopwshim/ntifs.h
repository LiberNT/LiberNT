/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host declarations for the PCI restart test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* Host-native minimal kernel-type shim for compiling the PCI bus driver power
 * sequencing unit outside the kernel. Provides only the types pci.h names. */
#ifndef HOSTSHIM_NTIFS_H
#define HOSTSHIM_NTIFS_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define NTAPI

#ifndef EXTERN_C
#define EXTERN_C extern
#endif
#define _In_
#define _Inout_
#define _Inout_opt_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Out_writes_bytes_(x)
#define _Out_writes_bytes_opt_(x)
#define _In_reads_bytes_(x)
#define CODE_SEG(x)
#define PAGED_CODE()
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define NTAPIFWMI
#define FORCEINLINE static inline
#define IN
#define OUT
#define OPTIONAL
#define CONST const
#define VOID void
typedef void *PVOID;
typedef char CHAR;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, *PLONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef wchar_t WCHAR;
typedef int32_t NTSTATUS;
typedef void *HANDLE;
typedef UCHAR KIRQL;
typedef UCHAR KPROCESSOR_MODE;
typedef uintptr_t KSPIN_LOCK, *PKSPIN_LOCK;
typedef uintptr_t KAFFINITY;
typedef int32_t NTSTATUS;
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
#define STATUS_DEVICE_POWER_FAILURE ((NTSTATUS)0xC000009EL)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225L)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000EL)
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182L)

#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2

typedef union _LARGE_INTEGER {
    struct { ULONG LowPart; LONG HighPart; } u;
    int64_t QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

typedef union _PHYSICAL_ADDRESS {
    struct { ULONG LowPart; LONG HighPart; } u;
    int64_t QuadPart;
} PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct _DEVICE_OBJECT *PDEVICE_OBJECT;
typedef struct _IRP *PIRP;
typedef struct _IO_WORKITEM *PIO_WORKITEM;
typedef struct _IO_REMOVE_LOCK { ULONG Reserved; } IO_REMOVE_LOCK;
typedef struct _KEVENT { ULONG Reserved; } KEVENT, *PKEVENT;

typedef struct _UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING, *PUNICODE_STRING;

typedef struct _GUID {
    ULONG Data1;
    USHORT Data2;
    USHORT Data3;
    UCHAR Data4[8];
} GUID;

typedef struct _INTERFACE {
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PVOID InterfaceReference;
    PVOID InterfaceDereference;
} INTERFACE, *PINTERFACE;

typedef enum _DEVICE_POWER_STATE {
    PowerDeviceUnspecified = 0,
    PowerDeviceD0,
    PowerDeviceD1,
    PowerDeviceD2,
    PowerDeviceD3,
    PowerDeviceMaximum
} DEVICE_POWER_STATE, *PDEVICE_POWER_STATE;

typedef enum _SYSTEM_POWER_STATE {
    PowerSystemUnspecified = 0,
    PowerSystemWorking,
    PowerSystemSleeping1,
    PowerSystemSleeping2,
    PowerSystemSleeping3,
    PowerSystemHibernate,
    PowerSystemShutdown,
    PowerSystemMaximum
} SYSTEM_POWER_STATE, *PSYSTEM_POWER_STATE;

typedef union _POWER_STATE {
    SYSTEM_POWER_STATE SystemState;
    DEVICE_POWER_STATE DeviceState;
} POWER_STATE, *PPOWER_STATE;

#define KernelMode 0
#define Executive 0
#define IO_NO_INCREMENT 0
#define DelayedWorkQueue 0
#define PowerActionNone 0
#define PCI_INVALID_VENDORID 0xFFFF

typedef enum _BUS_DATA_TYPE {
    PCIConfiguration = 4
} BUS_DATA_TYPE;

typedef struct _PCI_SLOT_NUMBER {
    union {
        struct {
            ULONG DeviceNumber:5;
            ULONG FunctionNumber:3;
            ULONG Reserved:24;
        } bits;
        ULONG AsULONG;
    } u;
} PCI_SLOT_NUMBER, *PPCI_SLOT_NUMBER;

#define PCI_TYPE0_ADDRESSES 6
#define PCI_TYPE_32BIT 0x0
#define PCI_TYPE_20BIT 0x2
#define PCI_TYPE_64BIT 0x4
#define PCI_ADDRESS_IO_SPACE 0x1
#define PCI_ADDRESS_MEMORY_TYPE_MASK 0x6
#define PCI_ENABLE_MEMORY_SPACE 0x2
#define PCI_ENABLE_IO_SPACE 0x1
#define PCI_COMMON_HDR_LENGTH 0x40
#define PCI_DEVICE_TYPE 0
#define PCI_CONFIGURATION_TYPE(cfg) ((cfg)->HeaderType & ~0x80)
#define PCI_CAP_ID_PM 0x01
#define PCI_CAP_ID_MSI 0x05
#define PCI_CAP_ID_MSIX 0x11
#define PCI_PM_CTRL 0x4
#define PCI_MSI_FLAGS 0x2
#define PCI_MSI_ADDRESS_LO 0x4
#define PCI_MSI_ADDRESS_HI 0x8
#define PCI_MSI_DATA_32 0x8
#define PCI_MSI_DATA_64 0xC
#define PCI_MSI_FLAGS_ENABLE 0x1
#define PCI_MSIX_FLAGS 0x2
#define PCI_MSIX_TABLE 0x4
#define PCI_MSIX_PBA 0x8


#ifndef FIELD_OFFSET
#define FIELD_OFFSET(type, field) ((ULONG)offsetof(type, field))
#endif

#define PCI_TYPE1_ADDRESSES 2
#define PCI_TYPE2_ADDRESSES 5

/* PCI configuration space header, layout as published in the WDK. */
#define PCI_COMMON_HEADER_LAYOUT                \
  USHORT VendorID;                              \
  USHORT DeviceID;                              \
  USHORT Command;                               \
  USHORT Status;                                \
  UCHAR RevisionID;                             \
  UCHAR ProgIf;                                 \
  UCHAR SubClass;                               \
  UCHAR BaseClass;                              \
  UCHAR CacheLineSize;                          \
  UCHAR LatencyTimer;                           \
  UCHAR HeaderType;                             \
  UCHAR BIST;                                   \
  union {                                       \
    struct _PCI_HEADER_TYPE_0 {                 \
      ULONG BaseAddresses[PCI_TYPE0_ADDRESSES]; \
      ULONG CIS;                                \
      USHORT SubVendorID;                       \
      USHORT SubSystemID;                       \
      ULONG ROMBaseAddress;                     \
      UCHAR CapabilitiesPtr;                    \
      UCHAR Reserved1[3];                       \
      ULONG Reserved2;                          \
      UCHAR InterruptLine;                      \
      UCHAR InterruptPin;                       \
      UCHAR MinimumGrant;                       \
      UCHAR MaximumLatency;                     \
    } type0;                                    \
    struct _PCI_HEADER_TYPE_1 {                 \
      ULONG BaseAddresses[PCI_TYPE1_ADDRESSES]; \
      UCHAR PrimaryBus;                         \
      UCHAR SecondaryBus;                       \
      UCHAR SubordinateBus;                     \
      UCHAR SecondaryLatency;                   \
      UCHAR IOBase;                             \
      UCHAR IOLimit;                            \
      USHORT SecondaryStatus;                   \
      USHORT MemoryBase;                        \
      USHORT MemoryLimit;                       \
      USHORT PrefetchBase;                      \
      USHORT PrefetchLimit;                     \
      ULONG PrefetchBaseUpper32;                \
      ULONG PrefetchLimitUpper32;               \
      USHORT IOBaseUpper16;                     \
      USHORT IOLimitUpper16;                    \
      UCHAR CapabilitiesPtr;                    \
      UCHAR Reserved1[3];                       \
      ULONG ROMBaseAddress;                     \
      UCHAR InterruptLine;                      \
      UCHAR InterruptPin;                       \
      USHORT BridgeControl;                     \
    } type1;                                    \
    struct _PCI_HEADER_TYPE_2 {                 \
      ULONG SocketRegistersBaseAddress;         \
      UCHAR CapabilitiesPtr;                    \
      UCHAR Reserved;                           \
      USHORT SecondaryStatus;                   \
      UCHAR PrimaryBus;                         \
      UCHAR SecondaryBus;                       \
      UCHAR SubordinateBus;                     \
      UCHAR SecondaryLatency;                   \
      struct {                                  \
        ULONG Base;                             \
        ULONG Limit;                            \
      } Range[PCI_TYPE2_ADDRESSES-1];           \
      UCHAR InterruptLine;                      \
      UCHAR InterruptPin;                       \
      USHORT BridgeControl;                     \
    } type2;                                    \
  } u;

typedef struct _PCI_COMMON_HEADER {
  PCI_COMMON_HEADER_LAYOUT
} PCI_COMMON_HEADER, *PPCI_COMMON_HEADER;

typedef struct _PCI_COMMON_CONFIG {
  PCI_COMMON_HEADER DUMMYSTRUCTNAME;
  UCHAR DeviceSpecific[192];
} PCI_COMMON_CONFIG, *PPCI_COMMON_CONFIG;

#undef PCI_COMMON_HDR_LENGTH
#define PCI_COMMON_HDR_LENGTH (FIELD_OFFSET(PCI_COMMON_CONFIG, DeviceSpecific))


typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct _DRIVER_OBJECT *PDRIVER_OBJECT;
typedef struct _ACPI_EVAL_INPUT_BUFFER { ULONG Reserved; } ACPI_EVAL_INPUT_BUFFER, *PACPI_EVAL_INPUT_BUFFER;
typedef struct _ACPI_EVAL_OUTPUT_BUFFER { ULONG Reserved; } ACPI_EVAL_OUTPUT_BUFFER, *PACPI_EVAL_OUTPUT_BUFFER;
typedef void (NTAPI *PIO_COMPLETION_ROUTINE)(void);

/* Arbiter types named by pci.h prototypes. */
typedef enum _ARBITER_ACTION {
    ArbiterActionTestAllocation = 0
} ARBITER_ACTION;
typedef struct _ARBITER_PARAMETERS { ULONG Reserved; } ARBITER_PARAMETERS, *PARBITER_PARAMETERS;
typedef struct _ARBITER_INTERFACE { ULONG Reserved; } ARBITER_INTERFACE, *PARBITER_INTERFACE;

/* HAL bus access prototypes used by pci.h inline helpers. */
ULONG HalGetBusDataByOffset(ULONG BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length);
ULONG HalSetBusDataByOffset(ULONG BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length);
typedef ULONG (*pHalTranslateBusAddress)(void);
typedef ULONG (*pHalAssignSlotResources)(void);

#define RTL_NUMBER_OF(x) (sizeof(x)/sizeof((x)[0]))


KIRQL KeGetCurrentIrql(void);
NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval);
void KeStallExecutionProcessor(ULONG MicroSeconds);

#endif /* HOSTSHIM_NTIFS_H */
