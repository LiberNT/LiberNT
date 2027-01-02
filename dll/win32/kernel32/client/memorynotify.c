/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Low and high memory notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

HANDLE
WINAPI
CreateMemoryResourceNotification(MEMORY_RESOURCE_NOTIFICATION_TYPE Type)
{
    static const PCWSTR Names[] =
    {
        [LowMemoryResourceNotification] = L"\\KernelObjects\\LowMemoryCondition",
        [HighMemoryResourceNotification] = L"\\KernelObjects\\HighMemoryCondition",
    };
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE Event;

    if ((ULONG)Type >= RTL_NUMBER_OF(Names))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    RtlInitUnicodeString(&Name, Names[Type]);
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    Status = NtOpenEvent(&Event, EVENT_QUERY_STATE | SYNCHRONIZE, &Attributes);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return NULL;
    }

    return Event;
}

BOOL
WINAPI
QueryMemoryResourceNotification(HANDLE Notification, PBOOL State)
{
    EVENT_BASIC_INFORMATION Information;
    NTSTATUS Status;

    if (!Notification || Notification == INVALID_HANDLE_VALUE || !State)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = NtQueryEvent(Notification, EventBasicInformation, &Information, sizeof(Information), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    *State = Information.EventState != 0;
    return TRUE;
}
