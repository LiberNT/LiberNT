/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim data of the process and the system version its manifest supports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <compat_undoc.h>
#include <compatguid_undoc.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

#define LDRP_COMPAT_ELEMENTS 10

#ifdef _M_AMD64
extern ULONG NTAPI RtlGetCurrentDirectory_U_RtlpMsysDecoy(ULONG MaximumLength, PWSTR Buffer);
#endif

static
BOOLEAN
LdrpIsShimDataValid(
    _In_ const ReactOS_ShimData *ShimData)
{
    return ShimData->dwMagic == REACTOS_SHIMDATA_MAGIC && ShimData->dwSize == sizeof(*ShimData);
}

/* Every process gets shim data. The engine is needed when it names shims, or has a format only the engine knows. */
BOOLEAN
LdrpShimDataNeedsEngine(
    _In_ PVOID ShimData)
{
    const ReactOS_ShimData *Data = ShimData;

    return !LdrpIsShimDataValid(Data) || Data->dwExeCount != 0 || Data->dwLayerCount != 0;
}

/* The MSYS shim needs this private routine */
static
VOID
LdrpSetShimDataRoutine(
    _Inout_ ReactOS_ShimData *ShimData)
{
#ifdef _M_AMD64
    ShimData->RtlGetCurrentDirectory_U_RtlpMsysDecoy = &RtlGetCurrentDirectory_U_RtlpMsysDecoy;
#else
    UNREFERENCED_PARAMETER(ShimData);
#endif
}

static
BOOLEAN
LdrpIsCompatGuidDetectionDisabled(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\Policies\\Microsoft\\Windows\\AppCompat");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"DisableCompatGuidDetection");
    OBJECT_ATTRIBUTES ObjectAttributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(&KeyName, OBJ_CASE_INSENSITIVE);
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Bytes[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    } Value;
    ULONG Length;
    HANDLE Key;
    NTSTATUS Status;

    if (!NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes)))
        return FALSE;
    Status = NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Value, sizeof(Value), &Length);
    NtClose(Key);
    return NT_SUCCESS(Status) && Value.Information.Type == REG_DWORD &&
           Value.Information.DataLength == sizeof(ULONG) && *(UNALIGNED ULONG *)Value.Information.Data == TRUE;
}

/* The newest version that both the manifest and this system support, or 0 */
static
ULONG
LdrpFindSupportedVersion(
    _In_ const ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION *Information,
    _In_ ULONG Count)
{
    static const struct
    {
        ULONG Version;
        const GUID *Id;
    } Systems[] =
    {
        { _WIN32_WINNT_WIN10, &COMPAT_GUID_WIN10 },
        { _WIN32_WINNT_WINBLUE, &COMPAT_GUID_WIN81 },
        { _WIN32_WINNT_WIN8, &COMPAT_GUID_WIN8 },
        { _WIN32_WINNT_WIN7, &COMPAT_GUID_WIN7 },
        { _WIN32_WINNT_VISTA, &COMPAT_GUID_VISTA },
    };
    const ULONG SystemVersion = (VER_PRODUCTMAJORVERSION << 8) | VER_PRODUCTMINORVERSION;
    ULONG System, i;

    for (System = 0; System < RTL_NUMBER_OF(Systems); System++)
    {
        if (Systems[System].Version > SystemVersion)
            continue;
        for (i = 0; i < Count; i++)
        {
            if (Information->Elements[i].Type == ACTCTX_COMPATIBILITY_ELEMENT_TYPE_OS &&
                RtlEqualMemory(&Information->Elements[i].Id, Systems[System].Id, sizeof(GUID)))
            {
                return Systems[System].Version;
            }
        }
    }
    return 0;
}

static
ReactOS_ShimData *
LdrpCreateShimData(VOID)
{
    ReactOS_ShimData *ShimData = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ShimData));

    if (ShimData == NULL)
        return NULL;
    ShimData->dwSize = sizeof(*ShimData);
    ShimData->dwMagic = REACTOS_SHIMDATA_MAGIC;
    LdrpSetShimDataRoutine(ShimData);
    NtCurrentPeb()->pShimData = ShimData;
    return ShimData;
}

/* A version that is set already wins over the manifest */
VOID
NTAPI
LdrpInitializeProcessCompat(
    PVOID pProcessActctx,
    PVOID *pOldShimData)
{
    union
    {
        ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION Information;
        UCHAR Bytes[sizeof(ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION) +
                    LDRP_COMPAT_ELEMENTS * sizeof(COMPATIBILITY_CONTEXT_ELEMENT)];
    } Buffer;
    ReactOS_ShimData *ShimData = *pOldShimData;
    SIZE_T Size = 0;
    ULONG Version;
    NTSTATUS Status;

    if (ShimData != NULL)
    {
        if (!LdrpIsShimDataValid(ShimData))
        {
            DPRINT1("LDR: Shim data of an unknown format (0x%lx, %lu bytes)\n", ShimData->dwMagic, ShimData->dwSize);
            return;
        }
        LdrpSetShimDataRoutine(ShimData);
        if (ShimData->dwRosProcessCompatVersion != 0)
            return;
    }

    /* FIXME: a manifest with more elements than fit here is ignored */
    Status = RtlQueryInformationActivationContext(RTL_QUERY_ACTIVATION_CONTEXT_FLAG_NO_ADDREF, pProcessActctx, NULL,
                                                  CompatibilityInformationInActivationContext, &Buffer, sizeof(Buffer), &Size);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("LDR: No compatibility information of the process, status 0x%08lx\n", Status);
        return;
    }

    /* Nothing is written for a context without a manifest */
    if (Size == 0)
        return;

    Version = LdrpFindSupportedVersion(&Buffer.Information, Buffer.Information.ElementCount);
    if (Version == 0 || LdrpIsCompatGuidDetectionDisabled())
        return;
    if (ShimData == NULL)
        ShimData = LdrpCreateShimData();
    if (ShimData == NULL)
        return;
    ShimData->dwRosProcessCompatVersion = Version;
    *pOldShimData = ShimData;
}
