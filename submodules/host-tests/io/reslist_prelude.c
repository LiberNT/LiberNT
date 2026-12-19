/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim layer of the resource-list size exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>
#include <stdint.h>

typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR;
typedef uint8_t *PUCHAR;
typedef uint64_t ULONG64;
typedef uint64_t KAFFINITY;
typedef union _LARGE_INTEGER { int64_t QuadPart; } LARGE_INTEGER;
typedef LARGE_INTEGER PHYSICAL_ADDRESS;
typedef int INTERFACE_TYPE;
typedef void *PVOID;

#ifndef NTAPI
#define NTAPI
#endif
#ifndef IN
#define IN
#endif
#ifndef _In_
#define _In_
#endif
#ifndef FORCEINLINE
#define FORCEINLINE static inline
#endif
#ifndef ASSERT
#define ASSERT(e) do {} while (0)
#endif
#ifndef FIELD_OFFSET
#define FIELD_OFFSET(type, field) ((LONG)(LONG_PTR)&(((type *)0)->field))
#endif

#pragma pack(push, 4)
typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR {
  UCHAR Type;
  UCHAR ShareDisposition;
  USHORT Flags;
  union {
    struct { PHYSICAL_ADDRESS Start; ULONG Length; } Generic;
    struct { PHYSICAL_ADDRESS Start; ULONG Length; } Port;
    struct { ULONG Level; ULONG Vector; KAFFINITY Affinity; } Interrupt;
    struct {
      union {
        struct { ULONG Reserved; USHORT MessageCount; ULONG Vector; KAFFINITY Affinity; } Raw;
        struct { ULONG Level; ULONG Vector; KAFFINITY Affinity; } Translated;
      } DUMMYUNIONNAME;
    } MessageInterrupt;
    struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory;
    struct { ULONG Channel; ULONG Port; ULONG Reserved1; } Dma;
    struct { ULONG Channel; ULONG RequestLine; UCHAR TransferWidth; UCHAR Reserved1; UCHAR Reserved2; UCHAR Reserved3; } DmaV3;
    struct { ULONG Data[3]; } DevicePrivate;
    struct { ULONG Start; ULONG Length; ULONG Reserved; } BusNumber;
    struct { ULONG DataSize; ULONG Reserved1; ULONG Reserved2; } DeviceSpecificData;
    struct { PHYSICAL_ADDRESS Start; ULONG Length40; } Memory40;
    struct { PHYSICAL_ADDRESS Start; ULONG Length48; } Memory48;
    struct { PHYSICAL_ADDRESS Start; ULONG Length64; } Memory64;
    struct { UCHAR Class; UCHAR Type; UCHAR Reserved1; UCHAR Reserved2; ULONG IdLowPart; ULONG IdHighPart; } Connection;
  } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
#pragma pack(pop)

typedef struct _CM_PARTIAL_RESOURCE_LIST {
  USHORT Version;
  USHORT Revision;
  ULONG Count;
  CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1];
} CM_PARTIAL_RESOURCE_LIST;

typedef struct _CM_FULL_RESOURCE_DESCRIPTOR {
  INTERFACE_TYPE InterfaceType;
  ULONG BusNumber;
  CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;

typedef struct _CM_RESOURCE_LIST {
  ULONG Count;
  CM_FULL_RESOURCE_DESCRIPTOR List[1];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

#define CmResourceTypePort 1
#define CmResourceTypeInterrupt 2
#define CmResourceTypeMemory 3
#define CmResourceTypeDeviceSpecific 0xE
