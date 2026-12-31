/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - common functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

VOID
FxLdrAcquireLoadedModuleLock(VOID)
{
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock, TRUE);
}

VOID
FxLdrReleaseLoadedModuleLock(VOID)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&WdfLdrGlobals.LoadedModulesListLock));

    ExReleaseResourceLite(&WdfLdrGlobals.LoadedModulesListLock);
    KeLeaveCriticalRegion();
}

VOID
GetNameFromPath(
    _In_ PCUNICODE_STRING Path,
    _Out_ PUNICODE_STRING Name)
{
    USHORT end = Path->Length / sizeof(WCHAR);
    USHORT first = end;

    while (first > 0 && Path->Buffer[first - 1] != L'\\')
        first--;

    if (first == end || (first > 0 && end - first == 1))
    {
        RtlZeroMemory(Name, sizeof(*Name));
        return;
    }

    Name->Buffer = &Path->Buffer[first];
    Name->Length = (USHORT)((end - first) * sizeof(WCHAR));
    Name->MaximumLength = Name->Length;
}

static
NTSTATUS
CopyImageName(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION ImagePath,
    _Out_ PUNICODE_STRING ImageName)
{
    NTSTATUS status;
    UNICODE_STRING path;
    UNICODE_STRING name;
    USHORT size;

    if (ImagePath->Type != REG_SZ && ImagePath->Type != REG_EXPAND_SZ)
        return STATUS_OBJECT_TYPE_MISMATCH;

    if (ImagePath->DataLength == 0 || ImagePath->DataLength > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;

    path.Buffer = (PWCH)ImagePath->Data;
    path.Length = (USHORT)ImagePath->DataLength;
    path.MaximumLength = path.Length;

    if (path.Length >= sizeof(WCHAR) &&
        path.Buffer[path.Length / sizeof(WCHAR) - 1] == UNICODE_NULL)
    {
        path.Length -= sizeof(WCHAR);
    }

    GetNameFromPath(&path, &name);
    if (name.Length == 0)
        return STATUS_INVALID_PARAMETER;

    status = RtlUShortAdd(name.Length, sizeof(UNICODE_NULL), &size);
    if (!NT_SUCCESS(status))
        return status;

    ImageName->Buffer = ExAllocatePoolZero(PagedPool, size, WDFLDR_TAG);
    if (ImageName->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ImageName->MaximumLength = size;
    RtlCopyUnicodeString(ImageName, &name);
    ASSERT(ImageName->Length == name.Length);

    return STATUS_SUCCESS;
}

NTSTATUS
GetImageName(
    _In_ PCUNICODE_STRING ServicePath,
    _Out_ PUNICODE_STRING ImageName)
{
    NTSTATUS status;
    OBJECT_ATTRIBUTES objectAttributes;
    HANDLE keyHandle;
    PKEY_VALUE_PARTIAL_INFORMATION imagePath;
    UNICODE_STRING valueName = RTL_CONSTANT_STRING(L"ImagePath");

    RtlZeroMemory(ImageName, sizeof(*ImageName));

    InitializeObjectAttributes(&objectAttributes,
                               (PUNICODE_STRING)ServicePath,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE,
                               NULL,
                               NULL);

    status = ZwOpenKey(&keyHandle, KEY_READ, &objectAttributes);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: GetImageName failed with status 0x%x\n", status));
        return status;
    }

    status = FxLdrQueryData(keyHandle, &valueName, WDFLDR_TAG, &imagePath);
    ZwClose(keyHandle);
    if (NT_SUCCESS(status))
    {
        status = CopyImageName(imagePath, ImageName);
        ExFreePoolWithTag(imagePath, WDFLDR_TAG);
    }

    if (NT_SUCCESS(status))
    {
        __DBGPRINT(("Version Image Name \"%wZ\"\n", ImageName));
    }
    else
    {
        __DBGPRINT(("ERROR: GetImageName failed with status 0x%x\n", status));
    }

    return status;
}

static
NTSTATUS
QueryLoadedImages(
    _Out_ PAUX_MODULE_EXTENDED_INFO* Images,
    _Out_ PULONG ImagesSize)
{
    NTSTATUS status;
    PAUX_MODULE_EXTENDED_INFO images;

    *Images = NULL;

    do
    {
        status = AuxKlibQueryModuleInformation(ImagesSize, sizeof(*images), NULL);
        if (!NT_SUCCESS(status))
            return status;

        images = ExAllocatePoolZero(PagedPool, *ImagesSize, WDFLDR_TAG);
        if (images == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        status = AuxKlibQueryModuleInformation(ImagesSize, sizeof(*images), images);
        if (!NT_SUCCESS(status))
            ExFreePoolWithTag(images, WDFLDR_TAG);
    } while (status == STATUS_BUFFER_TOO_SMALL);

    if (NT_SUCCESS(status))
        *Images = images;

    return status;
}

NTSTATUS
GetImageInfo(
    _In_ PCUNICODE_STRING ImageName,
    _Out_ PVOID* ImageBase,
    _Out_ PULONG ImageSize)
{
    NTSTATUS status;
    ANSI_STRING ansiImageName;
    PAUX_MODULE_EXTENDED_INFO images;
    ULONG imagesSize;

    status = RtlUnicodeStringToAnsiString(&ansiImageName, ImageName, TRUE);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: RtlUnicodeStringToAnsiString failed with Status 0x%x\n", status));
        return status;
    }

    status = QueryLoadedImages(&images, &imagesSize);
    if (NT_SUCCESS(status))
    {
        for (ULONG i = 0; i < imagesSize / sizeof(*images); i++)
        {
            if (images[i].FileNameOffset < AUX_KLIB_MODULE_PATH_LEN &&
                _strnicmp(&images[i].FullPathName[images[i].FileNameOffset],
                          ansiImageName.Buffer,
                          ansiImageName.Length) == 0)
            {
                *ImageBase = images[i].BasicInfo.ImageBase;
                *ImageSize = images[i].ImageSize;
                break;
            }
        }

        ExFreePoolWithTag(images, WDFLDR_TAG);
    }
    else
    {
        __DBGPRINT(("ERROR: AuxKlibQueryModuleInformation failed with Status 0x%x\n", status));
    }

    RtlFreeAnsiString(&ansiImageName);

    return status;
}
