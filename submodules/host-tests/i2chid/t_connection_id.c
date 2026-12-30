/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connection id ACPI derives reaches the resource hub as the file name its parser reads back
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The ACPI bus driver hashes a namespace path and a resource into a 64 bit connection id (drivers/bus/acpi/buspdo.c),
 * the GenericSerialBus region handler hashes an AML descriptor the same way (drivers/bus/acpi/gsbregion.c), HID over
 * I2C renders the id it got in a connection descriptor into \Device\RESOURCE_HUB\<16 hex digits> (drivers/hid/hidi2c)
 * and the resource hub parses that name back into the id it stored (drivers/bus/reshub). Four modules, one number, and
 * nothing in the tree tested that they agree. The functions below are the real ones, extracted verbatim by
 * host_extract; the types they need are the published shapes of the SDK headers they include.
 *
 * The expected ids are FNV-1a 64 over the published constants the two hash sites use (offset basis
 * 1469598103934665603, prime 1099511628211), computed off line and written here as numbers, so a changed constant, a
 * changed fold order or a dropped multiply shows up as a failing check instead of silently renaming every connection.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

#define VOID void
#define FALSE 0
#define TRUE 1
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _In_reads_bytes_(n)

#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define FILE_READ_DATA 0x0001
#define FILE_WRITE_DATA 0x0002

/* ACPI_STATUS is UINT32 (acpica/include/actypes.h:448), ACPI_SIZE UINT64 on 64 bit (:134), ACPI_FULL_PATHNAME 0
   (:1051); ACPI_SUCCESS and ACPI_FAILURE are acpica/include/acexcep.h:64 and :65 */
#define ACPI_ALLOCATE_BUFFER ((ACPI_SIZE)-1)
#define ACPI_FULL_PATHNAME 0
#define AE_OK ((ACPI_STATUS)0)
#define AE_NOT_FOUND ((ACPI_STATUS)0x0005)
#define ACPI_SUCCESS(a) (!(a))
#define ACPI_ADR_SPACE_GSBUS 9 /* acpica/include/actypes.h:859, the space a GenericSerialBus operation region uses */

/* -fshort-wchar makes the host wchar_t 16 bits, which is what WCHAR means on Windows; a check below pins it. */
typedef wchar_t WCHAR;
typedef WCHAR *PWCHAR;
typedef unsigned char UCHAR, BOOLEAN, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef unsigned long long ULONGLONG, ULONG_PTR, ACPI_SIZE; /* ULONG_PTR is pointer sized; the long long keeps %llx honest */
typedef uint32_t ACPI_STATUS;
typedef long long LONGLONG;
typedef void *PVOID, *ACPI_HANDLE;
typedef ULONG_PTR KAFFINITY;
typedef struct { ACPI_SIZE Length; void *Pointer; } ACPI_BUFFER;
typedef union _LARGE_INTEGER
{
    struct { LONG LowPart; ULONG HighPart; };
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _UNICODE_STRING { USHORT Length; USHORT MaximumLength; PWCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { ACPI_HANDLE AcpiHandle; } PDO_DEVICE_DATA, *PPDO_DEVICE_DATA; /* buspdo.c reads only this field */
typedef struct { int References; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { int References; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef enum _KINTERRUPT_MODE { LevelSensitive, Latched } KINTERRUPT_MODE; /* xdk/ketypes.h */
#define UNICODE_NULL ((WCHAR)0) /* xdk/ntbasedef.h:632, the terminator the hub file size reserves a slot for */

/* The fields HidI2cParseResources and HidI2cOpenBus use, with the types hidi2c.c gives them */
typedef struct _HIDI2C_DEVICE_EXTENSION
{
    LARGE_INTEGER ConnectionId;
    KINTERRUPT_MODE InterruptMode;
    KAFFINITY InterruptAffinity;
    ULONG InterruptVector;
    BOOLEAN HaveConnection;
    BOOLEAN HaveInterrupt;
    BOOLEAN InterruptShared;
    PFILE_OBJECT BusFileObject;
    PDEVICE_OBJECT BusDeviceObject;
} HIDI2C_DEVICE_EXTENSION, *PHIDI2C_DEVICE_EXTENSION;

/* xdk/cmtypes.h:148-251 and :380-396, the connection and interrupt members of the translated descriptor */
typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR
{
    UCHAR Type;
    UCHAR ShareDisposition;
    USHORT Flags;
    union
    {
        struct { ULONG Level; ULONG Vector; KAFFINITY Affinity; } Interrupt;
        struct { UCHAR Class; UCHAR Type; UCHAR Reserved1; UCHAR Reserved2; ULONG IdLowPart; ULONG IdHighPart; } Connection;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct _CM_PARTIAL_RESOURCE_LIST
{
    USHORT Version;
    USHORT Revision;
    ULONG Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1];
} CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;
typedef struct _CM_FULL_RESOURCE_DESCRIPTOR
{
    ULONG InterfaceType;
    ULONG BusNumber;
    CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;
typedef struct _CM_RESOURCE_LIST { ULONG Count; CM_FULL_RESOURCE_DESCRIPTOR List[1]; } CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

#include "i2chid_cmtypes.h"
#include "i2chid_hub_names.h"
#include "i2chid_hub_ids.h"

static unsigned Checks, Failures;
static const char *Scenario;
#define CHECK(e, ...) do { \
    Checks++; \
    if (!(e)) { Failures++; printf("[%s] line %d: check failed: %s: ", Scenario, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } \
} while (0)

/* --------------------------------------------------------------- the environment stubs ----------------------------- */

/* ACPICA returns a NULL terminated pathname the caller frees with ACPI_FREE. A handle that is not mapped stands for a
   PDO whose node AcpiGetName cannot resolve, which is the branch buspdo.c falls back to. */
static const char PathTpad1[] = "\\_SB.PCI0.I2C1.TPAD";
static const char PathTpad2[] = "\\_SB.PCI0.I2C2.TPAD";
static const char PathI2c1[] = "\\_SB.PCI0.I2C1";
static int GetNameCalls, ReturnedPaths, FreedPaths;
static ULONG SeenNameType;

static ACPI_STATUS AcpiGetName(ACPI_HANDLE Handle, ULONG NameType, ACPI_BUFFER *Buffer)
{
    const char *Path = Handle == (ACPI_HANDLE)1 ? PathTpad1 :
                       Handle == (ACPI_HANDLE)2 ? PathTpad2 :
                       Handle == (ACPI_HANDLE)3 ? PathI2c1 : NULL;

    GetNameCalls++;
    SeenNameType = NameType;
    Buffer->Pointer = NULL;
    if (!Path) return AE_NOT_FOUND;
    Buffer->Pointer = strdup(Path);
    Buffer->Length = strlen(Path) + 1;
    ReturnedPaths++;
    return AE_OK;
}
#define ACPI_FREE(p) do { free(p); FreedPaths++; } while (0)

static void Wide(WCHAR *Dst, const char *Src)
{
    while (*Src) *Dst++ = (WCHAR)(unsigned char)*Src++;
    *Dst = 0;
}

static void RtlInitUnicodeString(PUNICODE_STRING String, const WCHAR *Content)
{
    size_t Chars = 0;

    while (Content[Chars]) Chars++;
    String->Length = (USHORT)(Chars * sizeof(WCHAR));
    String->MaximumLength = (USHORT)((Chars + 1) * sizeof(WCHAR));
    String->Buffer = (PWCHAR)Content;
}

/* RtlStringCbPrintfW for the conversions this chain uses, and no more: an unhandled one stops the run rather than
   answering a question the driver did not ask. The Windows long is 32 bits, so %lx takes the ULONG as an unsigned int,
   not as the host's 64 bit long. */
static NTSTATUS RtlStringCbPrintfW(WCHAR *Buffer, size_t SizeInBytes, const WCHAR *Format, ...)
{
    WCHAR Out[128];
    size_t Length = 0, Room = SizeInBytes / sizeof(WCHAR);
    va_list Arguments;
    const WCHAR *f;

    va_start(Arguments, Format);
    for (f = Format; *f; f++)
    {
        int Zero = 0, Width = 0;

        if (*f != L'%')
        {
            if (Length + 1 > Room) goto small;
            Out[Length++] = *f;
            continue;
        }
        f++;
        if (*f == L'%')
        {
            if (Length + 1 > Room) goto small;
            Out[Length++] = L'%';
            continue;
        }
        while (*f == L'0') { Zero = 1; f++; }
        while (*f >= L'1' && *f <= L'9') Width = Width * 10 + (*f++ - L'0');
        if (f[0] == L'l' && f[1] == L's')
        {
            const WCHAR *s = va_arg(Arguments, const WCHAR *);

            while (*s)
            {
                if (Length + 1 > Room) goto small;
                Out[Length++] = *s++;
            }
            f++;
            continue;
        }
        if (f[0] == L'l' && f[1] == L'x')
        {
            unsigned Value = va_arg(Arguments, unsigned);
            WCHAR Digits[16];
            int Count = 0;

            f++;
            do
            {
                unsigned Digit = Value & 0xF;

                Digits[Count++] = (WCHAR)(Digit < 10 ? L'0' + Digit : L'a' + Digit - 10);
                Value >>= 4;
            }
            while (Value);
            while (Count < Width) Digits[Count++] = Zero ? L'0' : L' ';
            if (Length + (size_t)Count + 1 > Room) goto small;
            while (Count) Out[Length++] = Digits[--Count];
            continue;
        }
        printf("RtlStringCbPrintfW was handed the conversion '%c', which this test does not implement\n", (int)*f);
        exit(2);
    }
    if (Length + 1 > Room) goto small;
    Out[Length] = 0;
    memcpy(Buffer, Out, (Length + 1) * sizeof(WCHAR));
    va_end(Arguments);
    return STATUS_SUCCESS;

small:
    va_end(Arguments);
    return STATUS_BUFFER_TOO_SMALL;
}

/* The hub object HID over I2C resolves. IoGetDeviceObjectPointer is handed a name on the caller's stack, so the
   characters are copied out before the frame goes away. */
static UNICODE_STRING HubPath;
static WCHAR HubPathChars[128];
static int HubLookups;
static ULONG HubAccess;
static NTSTATUS HubLookupStatus = STATUS_SUCCESS;
static FILE_OBJECT HubFile;
static DEVICE_OBJECT HubDevice;

static NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING Name, ULONG Access, PFILE_OBJECT *FileObject,
                                         PDEVICE_OBJECT *DeviceObject)
{
    HubLookups++;
    HubAccess = Access;
    if (!NT_SUCCESS(HubLookupStatus)) return HubLookupStatus;
    if (Name->Length >= sizeof(HubPathChars))
    {
        printf("the hub path the driver built does not fit the copy buffer\n");
        exit(2);
    }
    memcpy(HubPathChars, Name->Buffer, Name->Length);
    HubPath.Buffer = HubPathChars;
    HubPath.Length = Name->Length;
    HubPath.MaximumLength = Name->Length;
    *FileObject = &HubFile;
    *DeviceObject = &HubDevice;
    return STATUS_SUCCESS;
}

#include "i2chid_connection_buspdo.h"
#include "i2chid_connection_gsbregion.h"
#include "i2chid_connection_reshub.h"
#include "i2chid_connection_hidi2c.h"

/* The name a connection id has to be written as, spelled here without the driver's format string: the prefix the hub
   header defines, then the id high part first, eight lower case hex digits per part. */
static size_t HubPathOf(ULONGLONG Id, WCHAR *Dst)
{
    static const WCHAR Digits[] = L"0123456789abcdef";
    static const char Prefix[] = "\\Device\\RESOURCE_HUB\\";
    const char *p = Prefix;
    size_t Length = 0;
    int Part;

    while (*p) Dst[Length++] = (WCHAR)(unsigned char)*p++;
    for (Part = 1; Part >= 0; Part--)
    {
        ULONG Value = Part ? (ULONG)(Id >> 32) : (ULONG)Id;
        int Shift;

        for (Shift = 28; Shift >= 0; Shift -= 4) Dst[Length++] = Digits[(Value >> Shift) & 0xF];
    }
    Dst[Length] = 0;
    return Length;
}

/* Whether the characters of Text, NUL excluded, are the leading characters of Captured. Wide string helpers from the
   C library cannot be used here: -fshort-wchar makes WCHAR two bytes while glibc wants four. */
static int WideStartsWith(const WCHAR *Captured, const WCHAR *Text)
{
    for (; *Text; Text++, Captured++)
        if (*Captured != *Text)
            return 0;
    return 1;
}

/* A connection file name handed to the parser the way the hub's create dispatch hands it */
static WCHAR NameBuffer[64];
static UNICODE_STRING NameString;
static PUNICODE_STRING ConnectionName(const char *Text)
{
    Wide(NameBuffer, Text);
    RtlInitUnicodeString(&NameString, NameBuffer);
    return &NameString;
}

/* RhCreateClose parses FileObject->FileName, which is what the I/O manager leaves after the device part of the name
   the caller opened. LeafOf is that split: from the last separator on, separator included, which is the single
   leading backslash RhParseConnectionId tolerates. */
static UNICODE_STRING LeafString;
static PUNICODE_STRING LeafOf(PUNICODE_STRING Path)
{
    size_t Chars = Path->Length / sizeof(WCHAR);
    size_t Index = Chars;
    WCHAR *Buffer = Path->Buffer;

    while (Index--)
    {
        if (Buffer[Index] != L'\\') continue;
        LeafString.Buffer = Buffer + Index;
        LeafString.Length = (USHORT)((Chars - Index) * sizeof(WCHAR));
        LeafString.MaximumLength = LeafString.Length;
        return &LeafString;
    }
    LeafString.Buffer = Buffer;
    LeafString.Length = Path->Length;
    LeafString.MaximumLength = Path->Length;
    return &LeafString;
}

/* ------------------------------------------------------------------ scenarios -------------------------------------- */

static ULONGLONG Derive(ACPI_HANDLE Handle, ULONG Index, UCHAR Class, UCHAR Type)
{
    PDO_DEVICE_DATA Data;

    Data.AcpiHandle = Handle;
    return BuspGetConnectionId(&Data, Index, Class, Type);
}

/* A translated list in the shape buspdo.c:2020-2028 and :2844-2852 write: the id split across the two ULONGs of the
   connection descriptor, next to the interrupt the hub has to pair it with. */
static void BuildResources(PCM_RESOURCE_LIST List, ULONG Count, ULONGLONG Id, ULONG Vector, USHORT Flags,
                           UCHAR ShareDisposition)
{
    PCM_PARTIAL_RESOURCE_LIST Partial = &List->List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Connection = &Partial->PartialDescriptors[0];
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = &Partial->PartialDescriptors[1];

    List->Count = 1;
    Partial->Version = 0;
    Partial->Revision = 0;
    Partial->Count = Count;
    Connection->Type = CmResourceTypeConnection;
    Connection->ShareDisposition = 0;
    Connection->Flags = 0;
    Connection->u.Connection.Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Connection->u.Connection.Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
    Connection->u.Connection.IdLowPart = (ULONG)Id;
    Connection->u.Connection.IdHighPart = (ULONG)(Id >> 32);
    Interrupt->Type = CmResourceTypeInterrupt;
    Interrupt->ShareDisposition = ShareDisposition;
    Interrupt->Flags = Flags;
    Interrupt->u.Interrupt.Level = 0;
    Interrupt->u.Interrupt.Vector = Vector;
    Interrupt->u.Interrupt.Affinity = 1;
}

/* cmtypes.h sizes a CM_RESOURCE_LIST for one partial descriptor, the same way the interface declares the variable
   length lists the PnP manager returns. The list buspdo writes for a Serial IO I2C device carries the connection and
   the interrupt next to it, so the copy this test fills has room for both. */
static union
{
    CM_RESOURCE_LIST Head;
    UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 4 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
} ResourceListMemory;

int main(void)
{
    PCM_RESOURCE_LIST ResourceList = &ResourceListMemory.Head;
    HIDI2C_DEVICE_EXTENSION Extension;
    ULONGLONG Id, Other, Again;
    LARGE_INTEGER Parsed;
    WCHAR Expected[128];
    size_t Chars;
    static const UCHAR GsbDescriptor[] =
    {
        0x8e, 0x12, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x78,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x0c, 0x1e
    };
    UCHAR Changed[sizeof(GsbDescriptor)];

    Scenario = "the widths the shared names are sized from";
    CHECK(sizeof(WCHAR) == 2, "WCHAR is %u bytes, this suite needs -fshort-wchar", (unsigned)sizeof(WCHAR));
    CHECK(RESOURCE_HUB_CONNECTION_FILE_SIZE == 34, "connection file size %u", (unsigned)RESOURCE_HUB_CONNECTION_FILE_SIZE);
    CHECK(RESOURCE_HUB_CONNECTION_FILE_CHARS == 17, "connection file chars %u", (unsigned)RESOURCE_HUB_CONNECTION_FILE_CHARS);
    CHECK(sizeof(RESOURCE_HUB_DEVICE_NAME_PREFIX) / sizeof(WCHAR) - 1 == 21, "prefix chars %u",
          (unsigned)(sizeof(RESOURCE_HUB_DEVICE_NAME_PREFIX) / sizeof(WCHAR) - 1));
    CHECK(RESOURCE_HUB_PATH_CHARS == 21 + 16 + 1, "path chars %u", (unsigned)RESOURCE_HUB_PATH_CHARS);
    CHECK(RESOURCE_HUB_PATH_SIZE == 21 * sizeof(WCHAR) + RESOURCE_HUB_CONNECTION_FILE_SIZE, "path size %u",
          (unsigned)RESOURCE_HUB_PATH_SIZE);
    CHECK(sizeof(ResourceListMemory) >=
              sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR),
          "the list storage holds %u bytes, less than a header and two descriptors", (unsigned)sizeof(ResourceListMemory));

    Scenario = "the id ACPI derives is FNV-1a of the path, the index and the class and type";
    Id = Derive((ACPI_HANDLE)1, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Id == 0x037b9a0c2b2dbeb4ULL, "id 0x%016llx", Id);
    CHECK(SeenNameType == ACPI_FULL_PATHNAME, "buspdo asked ACPICA for name type %u", SeenNameType);
    Other = Derive((ACPI_HANDLE)1, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Other == Id, "deriving the same resource twice gave 0x%016llx", Other);
    Other = Derive((ACPI_HANDLE)1, 1, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Other == 0x037c360c2b31aaf1ULL && Other != Id, "resource index 1 instead of 0: 0x%016llx", Other);
    Other = Derive((ACPI_HANDLE)2, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Other == 0x960d118b17efcd1bULL && Other != Id, "the same device under a second controller: 0x%016llx", Other);
    Other = Derive((ACPI_HANDLE)1, 0, CM_RESOURCE_CONNECTION_CLASS_GPIO, CM_RESOURCE_CONNECTION_TYPE_GPIO_IO);
    CHECK(Other == 0x037e9d0c2b32dccdULL && Other != Id, "the GPIO class and type over the same path: 0x%016llx", Other);
    Other = Derive((ACPI_HANDLE)3, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Other == 0xfe4fa4d5adc3c1b7ULL && Other != Id, "the controller node itself: 0x%016llx", Other);
    CHECK(FreedPaths == ReturnedPaths, "ACPICA returned %d paths, %d were freed", ReturnedPaths, FreedPaths);

    Scenario = "a PDO whose name cannot be read still gets a usable id";
    Other = Derive((ACPI_HANDLE)&Extension, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    Again = Derive((ACPI_HANDLE)&Extension, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Other != 0 && Again == Other, "the handle fallback hash gave 0x%016llx then 0x%016llx", Other, Again);
    Again = Derive((ACPI_HANDLE)ResourceList, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Again != 0 && Again != Other, "two PDOs with no readable name hashed to 0x%016llx both", Again);
    CHECK(GetNameCalls > 0, "an unreadable name never reached ACPICA");
    CHECK(FreedPaths == ReturnedPaths, "the fallback path leaked: %d returned, %d freed", ReturnedPaths, FreedPaths);
    Id = Derive((ACPI_HANDLE)1, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);

    Scenario = "the id survives the descriptor and HID over I2C reads it back";
    memset(&Extension, 0, sizeof(Extension));
    BuildResources(ResourceList, 2, Id, 0x17, CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE, CmResourceShareDriverExclusive);
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_SUCCESS, "parse of the translated list");
    CHECK(Extension.HaveConnection && Extension.HaveInterrupt, "connection %d interrupt %d",
          Extension.HaveConnection, Extension.HaveInterrupt);
    CHECK((ULONGLONG)Extension.ConnectionId.QuadPart == Id, "the extension kept 0x%016llx",
          (ULONGLONG)Extension.ConnectionId.QuadPart);
    CHECK(Extension.InterruptVector == 0x17 && Extension.InterruptAffinity == 1, "vector %lu affinity %llu",
          (unsigned long)Extension.InterruptVector, (unsigned long long)Extension.InterruptAffinity);
    CHECK(Extension.InterruptMode == LevelSensitive && !Extension.InterruptShared, "mode %d shared %d",
          Extension.InterruptMode, Extension.InterruptShared);
    Chars = HubPathOf(Id, Expected);
    CHECK(HidI2cOpenBus(&Extension) == STATUS_SUCCESS, "open bus");
    CHECK(HubLookups == 1, "hub lookups %d", HubLookups);
    CHECK(HubAccess == (FILE_READ_DATA | FILE_WRITE_DATA), "desired access 0x%lx", (unsigned long)HubAccess);
    CHECK(HubPath.Length == (USHORT)(Chars * sizeof(WCHAR)), "the driver named %u characters, here they are %u",
          (unsigned)(HubPath.Length / sizeof(WCHAR)), (unsigned)Chars);
    CHECK(memcmp(HubPathChars, Expected, HubPath.Length) == 0, "the hub path is not the id ACPI derived");
    CHECK(Chars + 1 == RESOURCE_HUB_PATH_CHARS, "%u rendered characters into a %u buffer", (unsigned)Chars,
          (unsigned)RESOURCE_HUB_PATH_CHARS);

    Scenario = "the name HID over I2C opens is a file of the hub the create dispatch can read";
    CHECK(WideStartsWith(HubPathChars, RESOURCE_HUB_DEVICE_NAME), "the path does not open \\Device\\RESOURCE_HUB");
    CHECK(WideStartsWith(HubPathChars, RESOURCE_HUB_DEVICE_NAME_PREFIX), "the device part is not followed by a separator");
    CHECK(HubPath.Length / sizeof(WCHAR) ==
              sizeof(RESOURCE_HUB_DEVICE_NAME_PREFIX) / sizeof(WCHAR) - 1 + 16,
          "the name is %u characters, not the prefix plus sixteen digits", (unsigned)(HubPath.Length / sizeof(WCHAR)));
    /* The I/O manager strips the device part, so RhCreateClose (reshub.c:270-300) parses the leaf of the name the
       caller opened, never the whole path. That is why RhParseConnectionId skips one leading backslash. */
    Parsed.QuadPart = -1;
    CHECK(!RhParseConnectionId(&HubPath, &Parsed), "the hub read an id out of a whole path");
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(LeafOf(&HubPath), &Parsed), "the hub rejected the file name of the path it opened");
    CHECK((ULONGLONG)Parsed.QuadPart == Id, "the hub read 0x%016llx back from 0x%016llx",
          (ULONGLONG)Parsed.QuadPart, Id);

    Scenario = "the interrupt half of the resources and what a missing one costs";
    memset(&Extension, 0, sizeof(Extension));
    BuildResources(ResourceList, 2, Id, 0x18, CM_RESOURCE_INTERRUPT_LATCHED, CmResourceShareShared);
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_SUCCESS, "parse with the latched flag");
    CHECK(Extension.InterruptMode == Latched, "mode %d", Extension.InterruptMode);
    CHECK(Extension.InterruptShared, "the shared disposition was not read back");
    memset(&Extension, 0, sizeof(Extension));
    ResourceList->List[0].PartialResourceList.Count = 1;
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_DEVICE_CONFIGURATION_ERROR, "a connection alone");
    CHECK(Extension.HaveConnection && !Extension.HaveInterrupt, "connection %d interrupt %d",
          Extension.HaveConnection, Extension.HaveInterrupt);
    memset(&Extension, 0, sizeof(Extension));
    ResourceList->List[0].PartialResourceList.Count = 2;
    ResourceList->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_DEVICE_CONFIGURATION_ERROR, "an interrupt alone");
    CHECK(!Extension.HaveConnection && Extension.HaveInterrupt, "connection %d interrupt %d",
          Extension.HaveConnection, Extension.HaveInterrupt);
    ResourceList->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeConnection;
    memset(&Extension, 0, sizeof(Extension));
    CHECK(HidI2cParseResources(&Extension, NULL) == STATUS_DEVICE_CONFIGURATION_ERROR, "no resource list at all");
    memset(&Extension, 0, sizeof(Extension));
    ResourceList->Count = 0;
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_DEVICE_CONFIGURATION_ERROR, "an empty resource list");
    ResourceList->Count = 1;
    memset(&Extension, 0, sizeof(Extension));
    {
        /* buspdo.c appends the connection after the interrupt for some resources, so the driver cannot assume an
           order: swap the two whole descriptors rather than their types, which would leave both halves in one. */
        CM_PARTIAL_RESOURCE_DESCRIPTOR First = ResourceList->List[0].PartialResourceList.PartialDescriptors[0];

        ResourceList->List[0].PartialResourceList.PartialDescriptors[0] =
            ResourceList->List[0].PartialResourceList.PartialDescriptors[1];
        ResourceList->List[0].PartialResourceList.PartialDescriptors[1] = First;
    }
    CHECK(HidI2cParseResources(&Extension, ResourceList) == STATUS_SUCCESS, "the interrupt first still pairs");
    CHECK((ULONGLONG)Extension.ConnectionId.QuadPart == Id, "id 0x%016llx read from the second descriptor",
          (ULONGLONG)Extension.ConnectionId.QuadPart);
    CHECK(Extension.InterruptVector == 0x18 && Extension.InterruptMode == Latched && Extension.InterruptShared,
          "the interrupt in the first slot was not the one written: vector %lu mode %d shared %d",
          (unsigned long)Extension.InterruptVector, Extension.InterruptMode, Extension.InterruptShared);
    {
        CM_PARTIAL_RESOURCE_DESCRIPTOR First = ResourceList->List[0].PartialResourceList.PartialDescriptors[0];

        ResourceList->List[0].PartialResourceList.PartialDescriptors[0] =
            ResourceList->List[0].PartialResourceList.PartialDescriptors[1];
        ResourceList->List[0].PartialResourceList.PartialDescriptors[1] = First;
    }

    Scenario = "the grammar the hub parses a connection name with";
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(ConnectionName("0123456789abcdef"), &Parsed) &&
          (ULONGLONG)Parsed.QuadPart == 0x0123456789abcdefULL, "16 lower case digits read as 0x%016llx",
          (ULONGLONG)Parsed.QuadPart);
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(ConnectionName("0123456789ABCDEF"), &Parsed) &&
          (ULONGLONG)Parsed.QuadPart == 0x0123456789abcdefULL, "upper case is the same id");
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(ConnectionName("\\0123456789abcdef"), &Parsed) &&
          (ULONGLONG)Parsed.QuadPart == 0x0123456789abcdefULL, "one leading backslash was not tolerated");
    CHECK(!RhParseConnectionId(ConnectionName("\\\\0123456789abcdef"), &Parsed), "two leading backslashes accepted");
    CHECK(!RhParseConnectionId(ConnectionName("0123456789abcde"), &Parsed), "15 digits accepted");
    CHECK(!RhParseConnectionId(ConnectionName("0123456789abcdef0"), &Parsed), "17 digits accepted");
    CHECK(!RhParseConnectionId(ConnectionName(""), &Parsed), "an empty name accepted");
    CHECK(!RhParseConnectionId(NULL, &Parsed), "a NULL name accepted");
    CHECK(!RhParseConnectionId(&(UNICODE_STRING){sizeof(NameBuffer) - sizeof(WCHAR), sizeof(NameBuffer), NULL}, &Parsed),
          "a name without a buffer accepted");
    CHECK(!RhParseConnectionId(ConnectionName("0123456789abcdeg"), &Parsed), "a non hex character accepted");
    CHECK(!RhParseConnectionId(ConnectionName("0123456789abcd f"), &Parsed), "a space accepted");
    CHECK(!RhParseConnectionId(ConnectionName("0123456789abcdef:Zone.Identifier"), &Parsed), "trailing text accepted");
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(ConnectionName("0000000000000000"), &Parsed) && Parsed.QuadPart == 0,
          "all zeros no longer reads as the zero id");
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(ConnectionName("ffffffffffffffff"), &Parsed) &&
          (ULONGLONG)Parsed.QuadPart == 0xFFFFFFFFFFFFFFFFULL, "all F read as 0x%016llx", (ULONGLONG)Parsed.QuadPart);

    Scenario = "every digit of the name carries the connection";
    {
        size_t Name = HubPath.Length / sizeof(WCHAR) - 16; /* the file name starts after the prefix */
        PUNICODE_STRING Leaf = LeafOf(&HubPath);

        CHECK(HubPath.Length / sizeof(WCHAR) == 21 + 16, "the captured name is %u characters",
              (unsigned)(HubPath.Length / sizeof(WCHAR)));
        CHECK(Leaf->Length == 17 * sizeof(WCHAR), "the leaf of the opened name is %u characters",
              (unsigned)(Leaf->Length / sizeof(WCHAR)));
        for (int Position = 0; Position < 16; Position++)
        {
            WCHAR *Digit = &HubPathChars[Name + Position];
            WCHAR Was = *Digit;

            *Digit = (WCHAR)(Was == L'0' ? L'1' : L'0');
            Parsed.QuadPart = -1;
            CHECK(RhParseConnectionId(Leaf, &Parsed) && (ULONGLONG)Parsed.QuadPart != Id,
                  "digit %d of the name does not reach the id (0x%016llx)", Position + 1, (ULONGLONG)Parsed.QuadPart);
            *Digit = (WCHAR)(Was == L'9' ? L'8' : L'9');
            Parsed.QuadPart = -1;
            CHECK(RhParseConnectionId(Leaf, &Parsed) && (ULONGLONG)Parsed.QuadPart != Id,
                  "digit %d moved the id to the same value", Position + 1);
            *Digit = Was;
        }
        Parsed.QuadPart = -1;
        CHECK(RhParseConnectionId(Leaf, &Parsed) && (ULONGLONG)Parsed.QuadPart == Id,
              "the name no longer round trips after the walk");
    }

    Scenario = "the GenericSerialBus hash folds the space code and the AML descriptor";
    CHECK(AcpiGsbConnectionId(GsbDescriptor, sizeof(GsbDescriptor)) == 0x66b1a02b4baaee56ULL, "gsb id 0x%016llx",
          AcpiGsbConnectionId(GsbDescriptor, sizeof(GsbDescriptor)));
    CHECK(AcpiGsbConnectionId(GsbDescriptor, 0) == 0x44bd32d473cd037eULL, "an empty descriptor gave 0x%016llx",
          AcpiGsbConnectionId(GsbDescriptor, 0));
    memcpy(Changed, GsbDescriptor, sizeof(Changed));
    Changed[17] = 0x0d;
    Other = AcpiGsbConnectionId(Changed, sizeof(Changed));
    CHECK(Other == 0x66b4e22b4bad9453ULL && Other != AcpiGsbConnectionId(GsbDescriptor, sizeof(GsbDescriptor)),
          "one descriptor byte off: 0x%016llx", Other);
    Id = AcpiGsbConnectionId(GsbDescriptor, sizeof(GsbDescriptor));
    Chars = HubPathOf(Id, Expected);
    HubPath.Buffer = Expected;
    HubPath.Length = (USHORT)(Chars * sizeof(WCHAR));
    HubPath.MaximumLength = sizeof(Expected);
    Parsed.QuadPart = -1;
    CHECK(RhParseConnectionId(LeafOf(&HubPath), &Parsed) && (ULONGLONG)Parsed.QuadPart == Id,
          "the hub could not read back a GSBUS connection name");

    Scenario = "a secondary Gsiv is a connection the hub can name too";
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID(0x17) == 0x8000000100000017ULL, "gsiv 0x17 -> 0x%016llx",
          RH_SECONDARY_INTERRUPT_CONNECTION_ID(0x17));
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID(0) == 0x8000000100000000ULL, "gsiv 0 -> 0x%016llx",
          RH_SECONDARY_INTERRUPT_CONNECTION_ID(0));
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID((LONG)-1) == 0x80000001FFFFFFFFULL,
          "a negative gsiv is masked to 32 bits: 0x%016llx", RH_SECONDARY_INTERRUPT_CONNECTION_ID((LONG)-1));
    for (int Gsiv = 1; Gsiv <= 3; Gsiv++)
    {
        ULONGLONG Secondary = RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv);

        Chars = HubPathOf(Secondary, Expected);
        HubPath.Buffer = Expected;
        HubPath.Length = (USHORT)(Chars * sizeof(WCHAR));
        Parsed.QuadPart = -1;
        CHECK(RhParseConnectionId(LeafOf(&HubPath), &Parsed) && (ULONGLONG)Parsed.QuadPart == Secondary,
              "gsiv %d does not survive its name: 0x%016llx", Gsiv, (ULONGLONG)Parsed.QuadPart);
    }

    Scenario = "the path buffer fits the name exactly, so one character less cannot work";
    Id = AcpiGsbConnectionId(GsbDescriptor, sizeof(GsbDescriptor));
    Chars = HubPathOf(Id, Expected);
    {
        WCHAR Tight[RESOURCE_HUB_PATH_CHARS - 1];

        CHECK(RtlStringCbPrintfW(Tight, sizeof(Tight), L"%ls%08lx%08lx", RESOURCE_HUB_DEVICE_NAME_PREFIX,
                                 (ULONG)(Id >> 32), (ULONG)Id) == STATUS_BUFFER_TOO_SMALL,
              "a buffer one character short was accepted");
        CHECK(RtlStringCbPrintfW(HubPathChars, sizeof(HubPathChars), L"%ls%08lx%08lx", RESOURCE_HUB_DEVICE_NAME_PREFIX,
                                 (ULONG)(Id >> 32), (ULONG)Id) == STATUS_SUCCESS, "the size the driver uses was refused");
        CHECK(memcmp(HubPathChars, Expected, (Chars + 1) * sizeof(WCHAR)) == 0,
              "this test and the driver do not render the same name");
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
