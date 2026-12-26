/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A copy between two servers is not left to one of them (MS-SMB2 3.3.5.15.6: a key is one server's own)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <ntifs.h>
#include <windef.h>
#include <hostcheck.h>

typedef struct
{
    const WCHAR *Name;
    ULONG Characteristics;
    NTSTATUS NameStatus;
} REMOTE_FILE;

static ULONG KeysAsked;

NTSTATUS NTAPI
NtQueryVolumeInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Length, FS_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FileFsDeviceInformation && Length == sizeof(FILE_FS_DEVICE_INFORMATION));
    ((PFILE_FS_DEVICE_INFORMATION)Info)->Characteristics = ((REMOTE_FILE *)File)->Characteristics;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtQueryInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    const WCHAR *Name = ((REMOTE_FILE *)File)->Name;
    PFILE_NAME_INFORMATION Out = Info;
    ULONG i, Room = (Length - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName)) / sizeof(WCHAR);

    HOST_CHECK(Class == FileNameInformation);
    if (((REMOTE_FILE *)File)->NameStatus != STATUS_SUCCESS)
        return ((REMOTE_FILE *)File)->NameStatus;
    for (i = 0; Name[i] != 0; i++)
        if (i < Room)
            Out->FileName[i] = Name[i];
    Out->FileNameLength = i * sizeof(WCHAR);
    return i > Room ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

/* every server names its first open file with the same small number */
NTSTATUS NTAPI
NtFsControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, ULONG Code, PVOID In,
                ULONG InLength, PVOID Out, ULONG OutLength)
{
    HOST_CHECK(Code == 0x00140078 && OutLength >= 24);
    KeysAsked++;
    memset(Out, 0, OutLength);
    *(PUCHAR)Out = 1;
    Iosb->Information = OutLength;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
RtlEqualUnicodeString(PCUNICODE_STRING First, PCUNICODE_STRING Second, BOOLEAN IgnoreCase)
{
    ULONG i;

    HOST_CHECK(IgnoreCase);
    if (First->Length != Second->Length)
        return FALSE;
    for (i = 0; i < First->Length / sizeof(WCHAR); i++)
        if ((First->Buffer[i] | 0x20) != (Second->Buffer[i] | 0x20))
            return FALSE;
    return TRUE;
}

#include "dll/win32/kernel32/client/file/servercopy.h"

static VOID
Test(const WCHAR *From, const WCHAR *To, BOOL Expected)
{
    REMOTE_FILE Source = { From, FILE_REMOTE_DEVICE }, Dest = { To, FILE_REMOTE_DEVICE };
    SRV_COPYCHUNK_COPY Copy;

    KeysAsked = 0;
    HOST_CHECK(CopyGetServerKey(&Source, &Dest, &Copy) == Expected);
    HOST_CHECK(KeysAsked == (ULONG)Expected);
    HOST_CHECK(!Expected || Copy.SourceKey[0] == 1);
}

int
main(void)
{
    static WCHAR Long[2000];
    REMOTE_FILE Source = { L"\\nas\\data\\a", FILE_REMOTE_DEVICE }, Dest = { L"\\nas\\data\\b", 0 };
    SRV_COPYCHUNK_COPY Copy;
    ULONG i;

    Test(L"\\nas\\data\\a", L"\\nas\\data\\b", TRUE);
    Test(L"\\nas\\data\\a", L"\\NAS\\other\\folder\\a", TRUE);
    Test(L"\\nas\\data\\a", L"\\nas2\\data\\a", FALSE);
    Test(L"\\nas2\\data\\a", L"\\nas\\data\\a", FALSE);
    Test(L"\\first\\data\\a", L"\\other\\data\\a", FALSE);
    Test(L"\\", L"\\", FALSE);
    Test(L"", L"", FALSE);
    Test(L"\\nas", L"\\nas", FALSE);

    for (i = 0; i < RTL_NUMBER_OF(Long) - 1; i++)
        Long[i] = i < 6 ? L"\\nas\\d"[i] : L'x';
    Test(Long, L"\\nas\\data\\b", TRUE);
    Test(Long, L"\\nah\\data\\b", FALSE);

    KeysAsked = 0;
    HOST_CHECK(!CopyGetServerKey(&Source, &Dest, &Copy) && !CopyGetServerKey(&Dest, &Source, &Copy));
    Dest.Characteristics = FILE_REMOTE_DEVICE;
    Dest.NameStatus = STATUS_INVALID_PARAMETER;
    HOST_CHECK(!CopyGetServerKey(&Source, &Dest, &Copy) && !CopyGetServerKey(&Dest, &Source, &Copy));
    HOST_CHECK(KeysAsked == 0);
    return HOST_CHECK_DONE();
}
