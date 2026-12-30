/*
 * PROJECT:     LiberNT IP Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Collect adapter errors only for interface rows returning statistics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "iphlpapi_private.h"
#include <netioapi.h>
#include <netiodef.h>
#include <tcpip_undoc.h>
#include <wine/nsi.h>

VOID
IphlpapiQueryIfErrors(struct nsi_ndis_ifinfo_dynamic *Dynamic, const struct nsi_ndis_ifinfo_static *Static,
                      DWORD Count, MIB_IF_TABLE_LEVEL Level)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE File;
    DWORD Index;

    if (Level == MibIfTableNormalWithoutStatistics)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            Dynamic[Index].in_errors = 0;
            Dynamic[Index].out_errors = 0;
        }
        return;
    }

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < Count; ++Index)
    {
        IP4_INTERFACE_STATISTICS Statistics = {0};

        if (Static[Index].type == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        Statistics.Link.Base.Index = Static[Index].if_index;
        Status = NtDeviceIoControlFile(File, NULL, NULL, NULL, &IoStatus, IOCTL_IP_QUERY_INTERFACE,
                                       &Statistics.Link.Base, sizeof(Statistics.Link.Base), &Statistics, sizeof(Statistics));
        if (NT_SUCCESS(Status) && IoStatus.Information == sizeof(Statistics))
        {
            Dynamic[Index].in_errors = Statistics.InErrors;
            Dynamic[Index].out_errors = Statistics.OutErrors;
        }
    }
    NtClose(File);
}
