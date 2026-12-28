/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DOS name and allocation returned for a file on the system volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

START_TEST(IoQueryFileDosDeviceName)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\ntdll.dll");
    WCHAR Buffer[MAX_PATH + 32];
    UNICODE_STRING Expected;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    POBJECT_NAME_INFORMATION Info = NULL;
    PFILE_OBJECT File;
    NTSTATUS Status;
    HANDLE Handle;

    RtlInitEmptyUnicodeString(&Expected, Buffer, sizeof(Buffer));
    Status = RtlAppendUnicodeToString(&Expected, SharedUserData->NtSystemRoot);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = RtlAppendUnicodeToString(&Expected, L"\\System32\\ntdll.dll");
    ok_eq_hex(Status, STATUS_SUCCESS);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(Handle, FILE_READ_ATTRIBUTES, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_pointer(ObGetObjectType(File), *IoFileObjectType);
        Status = IoQueryFileDosDeviceName(File, &Info);
        ok_irql(PASSIVE_LEVEL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status) && ok(Info != NULL, "No file name\n"))
        {
            ok_eq_pointer(Info->Name.Buffer, Info + 1);
            ok_eq_uint(Info->Name.Length, Expected.Length);
            ok_eq_uint(Info->Name.MaximumLength, Info->Name.Length + sizeof(WCHAR));
            if (Info->Name.Buffer && Info->Name.MaximumLength >= Info->Name.Length + sizeof(WCHAR))
            {
                ok_eq_uint(Info->Name.Buffer[Info->Name.Length / sizeof(WCHAR)], UNICODE_NULL);
                ok(RtlEqualUnicodeString(&Info->Name, &Expected, TRUE), "File name %wZ expected %wZ\n", &Info->Name, &Expected);
            }
            ExFreePool(Info);
        }
        ObDereferenceObject(File);
    }
    ZwClose(Handle);
}
