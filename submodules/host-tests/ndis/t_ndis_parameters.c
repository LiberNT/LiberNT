/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Open miniport configuration with and without a Parameters key
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0
#define VOID void
#define IN
#define _In_
#define _Inout_
#define _Out_
#define NT_SUCCESS(a) ((a) >= 0)
#define ASSERT assert
typedef unsigned int ULONG, *PULONG;
typedef unsigned short USHORT;
typedef int NTSTATUS, BOOLEAN;
typedef wchar_t WCHAR;
typedef const wchar_t *PCWSTR;
typedef void *HANDLE, **PHANDLE;
typedef struct
{
    USHORT Length, MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;
#define ExAllocatePoolWithTag(tag, size, owner) malloc(size)
#define ExFreePoolWithTag(p, tag) free(p)
#define NDIS6_WDF_CX_SIGNATURE 'xCWN'
#define NDIS6_DRIVER_BLOCK_SIGNATURE 'dMNn'
#define NDIS6_FILTER_MODULE_SIGNATURE 'mFNn'
#define NDIS6_FILTER_DRIVER_SIGNATURE 'dFNn'
#define NDIS6_PROTOCOL_DRIVER_SIGNATURE 'dPNn'
#define NDIS6_PROTOCOL_BINDING_SIGNATURE 'bPNn'
#define NDIS6_PROTOCOL_PENDING_OID_SIGNATURE 'dOPn'

typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct
{
    UNICODE_STRING *key;
} OBJECT_ATTRIBUTES;
typedef HANDLE NDIS_HANDLE, *PNDIS_HANDLE;
typedef int NDIS_STATUS;
typedef struct
{
    HANDLE NdisHandle;
} *PNDIS_CONFIGURATION_OBJECT;
typedef struct
{
    HANDLE Handle;
    BOOLEAN AdapterDefaults;
} MINIPORT_CONFIGURATION_CONTEXT, *PMINIPORT_CONFIGURATION_CONTEXT;
typedef struct
{
    ULONG sig;
    UNICODE_STRING RegistryPath;
} NDIS6_DRIVER_BLOCK, *PNDIS6_DRIVER_BLOCK;
typedef struct
{
    struct
    {
        UNICODE_STRING Name;
    } Characteristics;
} *PNDIS6_PROTOCOL_DRIVER_BLOCK;
typedef struct
{
    WCHAR *ServiceNameBuffer;
} *PNDIS6_FILTER_DRIVER_BLOCK;
typedef struct
{
    PNDIS6_FILTER_DRIVER_BLOCK DriverBlock;
} *PNDIS6_FILTER_MODULE;
typedef void *PNDIS6_PROTOCOL_BINDING;
typedef struct
{
    int IsNdis6;
    struct
    {
        void *DeviceObject, *PhysicalDeviceObject;
    } NdisMiniportBlock;
    UNICODE_STRING LwmConfigurationPath;
} *PLOGICAL_ADAPTER;
#define NTAPI
#define STATUS_INSUFFICIENT_RESOURCES -1
#define NDIS_STATUS_RESOURCES -1
#define NDIS_STATUS_INVALID_PARAMETER -2
#define NDIS_STATUS_FAILURE 0xc0000001u
#define NDIS_STATUS_SUCCESS 0
#define GET_LOGICAL_ADAPTER(p) ((PLOGICAL_ADAPTER)(p))
#define NDIS6_EXT(p) (p)
#define ExAllocatePool(tag, n) malloc(n)
#define IoOpenDeviceRegistryKey(...) -1
#define InitializeObjectAttributes(o, k, ...) ((o)->key = (k))
#define KeInitializeSpinLock(...)
#define InitializeListHead(...)
#define Ndis6BuildProtocolSection(...) -1
#define ZwClose(k) ((void)(k))
#define DbgPrint(...)
#define RtlInitUnicodeString(s, v)                                                                           \
    (*(s) = (UNICODE_STRING){wcslen(v) * sizeof(WCHAR), (wcslen(v) + 1) * sizeof(WCHAR), (v)})
#define RtlAppendUnicodeStringToString(s, v) RtlAppendUnicodeToString(s, (v)->Buffer)
static void RtlAppendUnicodeToString(UNICODE_STRING *s, PCWSTR str)
{
    int bytes = wcslen(str) * sizeof(WCHAR);
    assert(s->Length + bytes + sizeof(WCHAR) <= s->MaximumLength);
    wcscpy(s->Buffer + s->Length / sizeof(WCHAR), str);
    s->Length += bytes;
}

typedef size_t SIZE_T;
#define MAXUSHORT UINT16_MAX
#define STATUS_NAME_TOO_LONG (-6)
#define STATUS_OBJECT_NAME_NOT_FOUND (-3)
#define STATUS_ACCESS_DENIED (-4)
#define STATUS_OBJECT_PATH_NOT_FOUND (-5)
#define KEY_ALL_ACCESS 1
#define REG_OPTION_NON_VOLATILE 0
static NTSTATUS OpenStatus, CreateStatus;
static unsigned Opens, Creates;
static int Key;
static NTSTATUS ZwOpenKey(HANDLE *Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes)
{
    assert(Access == KEY_ALL_ACCESS);
    assert(!wcscmp(Attributes->key->Buffer,
                   L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test\\Parameters"));
    Opens++;
    if (NT_SUCCESS(OpenStatus))
        *Handle = &Key;
    return OpenStatus;
}
static NTSTATUS ZwCreateKey(HANDLE *Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, ULONG Title,
                            void *Class, ULONG Options, ULONG *Disposition)
{
    assert(Access == KEY_ALL_ACCESS && Options == REG_OPTION_NON_VOLATILE);
    assert(!wcscmp(Attributes->key->Buffer,
                   L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test\\Parameters"));
    Creates++;
    if (NT_SUCCESS(CreateStatus))
        *Handle = &Key;
    return CreateStatus;
}
#include "ndis_parameters_code.h"

static void Check(NDIS6_DRIVER_BLOCK *Driver, NTSTATUS Open, NTSTATUS Create, unsigned ExpectedCreates,
                  BOOLEAN Success)
{
    struct
    {
        HANDLE NdisHandle;
    } Config = {Driver};
    HANDLE Handle = &Config;
    Opens = Creates = 0;
    OpenStatus = Open;
    CreateStatus = Create;
    NDIS_STATUS Status = NdisOpenConfigurationEx((PNDIS_CONFIGURATION_OBJECT)&Config, &Handle);
    assert((Status == NDIS_STATUS_SUCCESS) == Success);
    assert(Opens == 1 && Creates == ExpectedCreates);
    if (Success)
    {
        PMINIPORT_CONFIGURATION_CONTEXT Ctx = Handle;
        assert(Ctx && Ctx->Handle == &Key && !Ctx->AdapterDefaults);
        free(Handle);
    }
    else
        assert(!Handle);
}

int main(void)
{
    WCHAR Path[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test";
    NDIS6_DRIVER_BLOCK Driver = {NDIS6_DRIVER_BLOCK_SIGNATURE,
                                 {sizeof(Path) - sizeof(WCHAR), sizeof(Path), Path}};
    Check(&Driver, 0, 0, 0, TRUE);
    Check(&Driver, STATUS_OBJECT_NAME_NOT_FOUND, 0, 1, TRUE);
    Check(&Driver, STATUS_OBJECT_NAME_NOT_FOUND, STATUS_ACCESS_DENIED, 1, FALSE);
    Check(&Driver, STATUS_ACCESS_DENIED, 0, 0, FALSE);
    Check(&Driver, STATUS_OBJECT_PATH_NOT_FOUND, 0, 0, FALSE);
    Driver.RegistryPath.Length = MAXUSHORT - 1;
    Opens = Creates = 0;
    struct
    {
        HANDLE NdisHandle;
    } Config = {&Driver};
    HANDLE Handle = &Key;
    assert(NdisOpenConfigurationEx((PNDIS_CONFIGURATION_OBJECT)&Config, &Handle) != NDIS_STATUS_SUCCESS);
    assert(!Handle && !Opens && !Creates);
    return 0;
}
