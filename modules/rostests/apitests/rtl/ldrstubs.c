#include <rtltests.h>
#include <pseh/pseh2.h>
#include <compat_undoc.h>
#include <compatguid_undoc.h>

#define NDEBUG
#include <debug.h>

BOOLEAN LdrpShutdownInProgress;
HANDLE LdrpShutdownThreadId;
RTL_CRITICAL_SECTION LdrpLoaderLock;
RTL_SRWLOCK LdrpModuleDatatableLock;
UNICODE_STRING LdrpKnownDllPath;

VOID
NTAPI
LdrpInitializeProcessCompat(PVOID pProcessActctx, PVOID* pOldShimData)
{
}

VOID NTAPI
AVrfInternalHeapFreeNotification(PVOID AllocationBase, SIZE_T AllocationSize)
{
    /* Stub for linking against rtl */
}

NTSTATUS
NTAPI
LdrpGetAlternateResourceModule(PVOID BaseAddress, ULONG_PTR Type, USHORT LanguageId, PVOID *ResourceBase)
{
    return STATUS_RESOURCE_DATA_NOT_FOUND;
}

NTSTATUS
NTAPI
LdrpGetNeutralResourceModule(PVOID BaseAddress, PVOID *ResourceBase)
{
    return STATUS_RESOURCE_DATA_NOT_FOUND;
}

PVOID
NTAPI
LdrpGetResourceModuleForEntry(PVOID BaseAddress, PVOID Entry)
{
    return BaseAddress;
}

LANGID
NTAPI
RtlpGetThreadUILanguage(VOID)
{
    return 0;
}

BOOLEAN
LdrpFindImageByAddress(
    _In_ PVOID Address,
    _Out_ PLDR_DATA_TABLE_ENTRY *Entry)
{
    UNREFERENCED_PARAMETER(Address);
    *Entry = NULL;
    return FALSE;
}

BOOLEAN
NTAPI
RtlpDebugPrintWanted(VOID)
{
    return FALSE;
}

NTSTATUS
NTAPI
RtlpDebugPrint(
    _In_ PSTRING DebugString,
    _In_ ULONG ComponentId,
    _In_ ULONG Level)
{
    UNREFERENCED_PARAMETER(DebugString);
    UNREFERENCED_PARAMETER(ComponentId);
    UNREFERENCED_PARAMETER(Level);
    return STATUS_SUCCESS;
}
