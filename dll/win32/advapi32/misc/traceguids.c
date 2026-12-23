/*
 * PROJECT:     LiberNT Advanced API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Legacy event trace provider enumeration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>
#include <wmistr.h>
#include <evntrace.h>

ULONG
WINAPI
EnumerateTraceGuids(PTRACE_GUID_PROPERTIES *GuidPropertiesArray,
                    ULONG PropertyArrayCount,
                    PULONG GuidCount)
{
    GUID *Guids = NULL;
    ULONG Size = 0, Returned = 0, Count, i, Status;
    BYTE Info[1024];

    if (!GuidPropertiesArray || !GuidCount)
        return ERROR_INVALID_PARAMETER;

    Status = EnumerateTraceGuidsEx(TraceGuidQueryList, NULL, 0, NULL, 0, &Size);
    if (Status != ERROR_INSUFFICIENT_BUFFER && Status != ERROR_SUCCESS)
        return Status;
    if (Size)
    {
        Guids = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Guids)
            return ERROR_NOT_ENOUGH_MEMORY;
        Status = EnumerateTraceGuidsEx(TraceGuidQueryList, NULL, 0, Guids, Size, &Returned);
        if (Status != ERROR_SUCCESS)
        {
            HeapFree(GetProcessHeap(), 0, Guids);
            return Status;
        }
    }

    Count = Returned / sizeof(GUID);
    *GuidCount = Count;
    if (Count > PropertyArrayCount)
    {
        HeapFree(GetProcessHeap(), 0, Guids);
        return ERROR_MORE_DATA;
    }

    for (i = 0; i < Count; i++)
    {
        PTRACE_GUID_PROPERTIES Props = GuidPropertiesArray[i];
        PTRACE_GUID_INFO GuidInfo = (PTRACE_GUID_INFO)Info;

        if (!Props)
        {
            HeapFree(GetProcessHeap(), 0, Guids);
            return ERROR_INVALID_PARAMETER;
        }
        ZeroMemory(Props, sizeof(*Props));
        Props->Guid = Guids[i];
        if (EnumerateTraceGuidsEx(TraceGuidQueryInfo, &Guids[i], sizeof(GUID), Info, sizeof(Info), &Size) == ERROR_SUCCESS &&
            GuidInfo->InstanceCount)
        {
            PTRACE_PROVIDER_INSTANCE_INFO Instance = (PTRACE_PROVIDER_INSTANCE_INFO)(GuidInfo + 1);

            if (Instance->EnableCount)
            {
                PTRACE_ENABLE_INFO Enable = (PTRACE_ENABLE_INFO)(Instance + 1);

                Props->IsEnable = Enable->IsEnabled != 0;
                Props->EnableLevel = Enable->Level;
                Props->EnableFlags = (ULONG)Enable->MatchAnyKeyword;
                Props->LoggerId = Enable->LoggerId;
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, Guids);
    return ERROR_SUCCESS;
}
