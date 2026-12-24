#include "k32_api.h"

/***********************************************************************
 *           GetProcessGroupAffinity   (kernelbase.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH GetProcessGroupAffinity( HANDLE process, USHORT *count, USHORT *array )
{
    ULONG length = 0;
    NTSTATUS status;

    if (!count)
    {
        SetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    if (!*count)
    {
        USHORT group;

        status = NtQueryInformationProcess(process, ProcessGroupInformation, &group, sizeof(group), &length);
        if (NT_SUCCESS(status)) status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        status = NtQueryInformationProcess(process, ProcessGroupInformation, array, *count * sizeof(*array), &length);
    }
    if (status == STATUS_INFO_LENGTH_MISMATCH && length) status = STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(status) || status == STATUS_BUFFER_TOO_SMALL) *count = (USHORT)(length / sizeof(*array));
    if (!NT_SUCCESS(status))
    {
        BaseSetLastNTError(status);
        return FALSE;
    }

    return TRUE;
}
