/*
 *  ReactOS kernel
 *  Copyright (C) 2002 ReactOS Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/filesystems/mup/mup.c
 * PURPOSE:          Multi UNC Provider
 * PROGRAMMER:       Eric Kohl
 *                   Pierre Schweitzer (pierre@reactos.org)
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#include "mup.h"

static FSRTL_ADVANCED_FCB_HEADER MupVolume;

static
BOOLEAN
MupIsVolume(
    _In_ PFILE_OBJECT FileObject)
{
    return FileObject->FsContext == &MupVolume;
}

static
NTSTATUS
MupCreate(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PFILE_OBJECT Related = FileObject->RelatedFileObject;
    PUNICODE_STRING FileName = &FileObject->FileName;
    PMUP_PROVIDER Provider;

    PAGED_CODE();

    if (FileName->Length == 0 && (Related == NULL || MupIsVolume(Related)))
    {
        FileObject->FsContext = &MupVolume;
        FileObject->FsContext2 = NULL;
        return MupCompleteRequest(Irp, STATUS_SUCCESS, FILE_OPENED);
    }

    if (Related != NULL)
    {
        if (FileName->Length != 0 && FileName->Buffer[0] == L'\\')
        {
            return MupCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
        }

        Provider = MupAcquireForwardedProvider(Related);
        if (Provider == NULL)
        {
            return MupCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
        }

        return MupForwardCreate(Provider, Irp);
    }

    if (FileName->Length >= 2 * sizeof(WCHAR) && FileName->Buffer[0] == L'\\' && FileName->Buffer[1] == L';')
    {
        return MupCreateThroughLink(Irp);
    }

    return MupRedirectCreate(Irp);
}

static
NTSTATUS
MupControlVolume(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    /* TODO: the queries of the providers, the known prefixes and the hardened paths */
    if (Stack->Parameters.FileSystemControl.FsControlCode != FSCTL_MUP_REGISTER_PROVIDER)
    {
        return MupCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }

    if (Irp->RequestorMode != KernelMode)
    {
        return MupCompleteRequest(Irp, STATUS_ACCESS_DENIED, 0);
    }

    Status = MupRegisterProvider(DeviceObject,
                                 Stack->FileObject,
                                 Irp->AssociatedIrp.SystemBuffer,
                                 Stack->Parameters.FileSystemControl.InputBufferLength);
    return MupCompleteRequest(Irp, Status, 0);
}

static
NTSTATUS
NTAPI
MupDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;

    if (FileObject == NULL)
    {
        return MupCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }

    if (Stack->MajorFunction == IRP_MJ_CREATE ||
        Stack->MajorFunction == IRP_MJ_CREATE_NAMED_PIPE ||
        Stack->MajorFunction == IRP_MJ_CREATE_MAILSLOT)
    {
        return MupCreate(Irp);
    }

    if (!MupIsVolume(FileObject))
    {
        return MupForwardRequest(Irp);
    }

    switch (Stack->MajorFunction)
    {
        case IRP_MJ_FILE_SYSTEM_CONTROL:
            return MupControlVolume(DeviceObject, Irp);

        case IRP_MJ_CLOSE:
            if (FileObject->FsContext2 != NULL)
            {
                MupDeregisterProvider(FileObject->FsContext2);
            }
            return MupCompleteRequest(Irp, STATUS_SUCCESS, 0);

        case IRP_MJ_CLEANUP:
            return MupCompleteRequest(Irp, STATUS_SUCCESS, 0);

        default:
            return MupCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\Mup");
    UNICODE_STRING LinkName = RTL_CONSTANT_STRING(L"\\DosDevices\\UNC");
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);

    MupInitializeProviders();
    MupInitializeForwarding();
    MupInitializeRedirection();

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i)
    {
        DriverObject->MajorFunction[i] = MupDispatch;
    }

    /* TODO: register the device as a file system, so that filters see the files on it */
    Status = IoCreateDevice(DriverObject,
                            0,
                            &DeviceName,
                            FILE_DEVICE_NETWORK_FILE_SYSTEM,
                            FILE_REMOTE_DEVICE | FILE_DEVICE_ALLOW_APPCONTAINER_TRAVERSAL,
                            FALSE,
                            &DeviceObject);
    if (NT_SUCCESS(Status))
    {
        IoCreateSymbolicLink(&LinkName, &DeviceName);
    }

    return Status;
}
