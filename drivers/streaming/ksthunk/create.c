/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation of pins by 32-bit programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksthunk.h"

#define PIN_NAME_SIZE sizeof(KSSTRING_Pin)

C_ASSERT(PIN_NAME_SIZE % sizeof(WCHAR) == 0);

/* The name of a pin carries its connection, which holds a handle. The terminator of the constant has the place of the separator. */
NTSTATUS
ThunkCreate(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PUNICODE_STRING Name = &FileObject->FileName;
    const USHORT Growth = sizeof(KSPIN_CONNECT) - sizeof(KSPIN_CONNECT32);
    UNICODE_STRING Class, Start;
    KSPIN_CONNECT32 Client;
    KSPIN_CONNECT Native;
    PUCHAR Buffer;
    USHORT Rest;

    PAGED_CODE();
    if (FileObject->RelatedFileObject == NULL || Name->Length < PIN_NAME_SIZE + sizeof(Client))
        return STATUS_SUCCESS;
    RtlInitUnicodeString(&Class, KSSTRING_Pin);
    Start.Buffer = Name->Buffer;
    Start.Length = Start.MaximumLength = Class.Length;
    if (!RtlEqualUnicodeString(&Start, &Class, TRUE) || Name->Buffer[Class.Length / sizeof(WCHAR)] != OBJ_NAME_PATH_SEPARATOR)
        return STATUS_SUCCESS;
    if (Name->Length > UNICODE_STRING_MAX_BYTES - Growth)
        return STATUS_INVALID_PARAMETER;

    RtlCopyMemory(&Client, (PUCHAR)Name->Buffer + PIN_NAME_SIZE, sizeof(Client));
    RtlZeroMemory(&Native, sizeof(Native));
    Native.Interface = Client.Interface;
    Native.Medium = Client.Medium;
    Native.PinId = Client.PinId;
    Native.PinToHandle = ThunkHandle(Client.PinToHandle);
    Native.Priority = Client.Priority;

    /* The I/O manager frees the name together with the file object */
    Buffer = ExAllocatePoolWithTag(PagedPool, Name->Length + Growth, 'mNoI');
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Rest = Name->Length - PIN_NAME_SIZE - sizeof(Client);
    RtlCopyMemory(Buffer, Name->Buffer, PIN_NAME_SIZE);
    RtlCopyMemory(Buffer + PIN_NAME_SIZE, &Native, sizeof(Native));
    RtlCopyMemory(Buffer + PIN_NAME_SIZE + sizeof(Native), (PUCHAR)Name->Buffer + PIN_NAME_SIZE + sizeof(Client), Rest);
    ExFreePool(Name->Buffer);
    Name->Buffer = (PWCH)Buffer;
    Name->Length += Growth;
    Name->MaximumLength = Name->Length;
    return STATUS_SUCCESS;
}
