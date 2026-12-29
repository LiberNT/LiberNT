/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise synchronous file reads and independent open positions from user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/rtlfuncs.h>
#include <string.h>

static NTSTATUS
OpenImage(PCWSTR Path, PHANDLE Handle)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io = {0};
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(Handle,
                        FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                        &Attributes,
                        &Io,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    if (NT_SUCCESS(Status) && (!*Handle || Io.Status != STATUS_SUCCESS || Io.Information != FILE_OPENED))
        return STATUS_DATA_ERROR;
    return Status;
}

static BOOLEAN
CheckPosition(HANDLE Handle, LONGLONG Expected)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK Io;

    return NtQueryInformationFile(Handle, &Io, &Position, sizeof(Position), FilePositionInformation) == STATUS_SUCCESS &&
           Io.Status == STATUS_SUCCESS && Io.Information == sizeof(Position) &&
           Position.CurrentByteOffset.QuadPart == Expected;
}

static BOOLEAN
CheckInvalidBuffers(HANDLE Handle, PUCHAR Buffer)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK Io;
    LARGE_INTEGER Offset;
    PVOID Bad = (PVOID)(ULONG_PTR)-1;

    Io.Status = STATUS_PENDING;
    Io.Information = MAXULONG_PTR;
    Offset.QuadPart = -3;
    if (NtReadFile(Handle, NULL, NULL, NULL, &Io, Buffer, 1, &Offset, NULL) != STATUS_INVALID_PARAMETER ||
        Io.Status != STATUS_PENDING || Io.Information != MAXULONG_PTR)
    {
        return FALSE;
    }
    Offset.QuadPart = 3;
    Buffer[0] = 0x5a;
    if (NtReadFile(Handle, NULL, NULL, NULL, &Io, Bad, 1, &Offset, NULL) != STATUS_ACCESS_VIOLATION ||
        NtReadFile(Handle, NULL, NULL, NULL, Bad, Buffer, 1, &Offset, NULL) != STATUS_ACCESS_VIOLATION ||
        NtReadFile(Handle, NULL, NULL, NULL, &Io, Buffer, 1, Bad, NULL) != STATUS_ACCESS_VIOLATION ||
        Buffer[0] != 0x5a || !CheckPosition(Handle, 0))
    {
        return FALSE;
    }
    Io.Status = STATUS_PENDING;
    Io.Information = MAXULONG_PTR;
    Position.CurrentByteOffset.QuadPart = -1;
    return NtQueryInformationFile(Handle, &Io, &Position, sizeof(Position) - 1, FilePositionInformation) ==
               STATUS_INFO_LENGTH_MISMATCH &&
           Io.Status == STATUS_PENDING && Io.Information == MAXULONG_PTR && Position.CurrentByteOffset.QuadPart == -1 &&
           NtQueryInformationFile(Handle, &Io, Buffer + 1, sizeof(FILE_STANDARD_INFORMATION), FileStandardInformation) ==
               STATUS_DATATYPE_MISALIGNMENT;
}

static BOOLEAN
CheckReads(HANDLE First, HANDLE Second, PUCHAR Buffer, ULONG Window)
{
    IO_STATUS_BLOCK Io;
    FILE_STANDARD_INFORMATION Standard;
    LARGE_INTEGER Offset;
    LONGLONG Total, Length;
    UCHAR Sample[8];

    if (NtQueryInformationFile(First, &Io, &Standard, sizeof(Standard), FileStandardInformation) != STATUS_SUCCESS ||
        Io.Status != STATUS_SUCCESS || Io.Information != sizeof(Standard) || Standard.Directory ||
        Standard.DeletePending || Standard.NumberOfLinks != 1 || Standard.EndOfFile.QuadPart <= Window ||
        Standard.AllocationSize.QuadPart < Standard.EndOfFile.QuadPart || !CheckPosition(First, 0) ||
        !CheckPosition(Second, 0))
    {
        return FALSE;
    }

    if (!CheckInvalidBuffers(First, Buffer))
        return FALSE;
    Length = Standard.EndOfFile.QuadPart;
    for (Total = 0; Total < Length; Total += Io.Information)
    {
        ULONG Bytes = (ULONG)min(Length - Total, Window);

        Buffer[Bytes] = 0x5a;
        if (NtReadFile(First, NULL, NULL, NULL, &Io, Buffer, Window, NULL, NULL) != STATUS_SUCCESS ||
            Io.Status != STATUS_SUCCESS || Io.Information != Bytes || Buffer[Bytes] != 0x5a ||
            !CheckPosition(First, Total + Bytes))
        {
            return FALSE;
        }
        if (!Total)
        {
            PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Buffer;

            if (Dos->e_magic != IMAGE_DOS_SIGNATURE || Dos->e_lfanew < sizeof(*Dos) ||
                Dos->e_lfanew > Window - sizeof(IMAGE_NT_HEADERS) || (Dos->e_lfanew & 3) ||
                ((PIMAGE_NT_HEADERS)(Buffer + Dos->e_lfanew))->Signature != IMAGE_NT_SIGNATURE)
            {
                return FALSE;
            }
        }
        if (Total + Bytes > Length - (LONGLONG)sizeof(Sample))
        {
            LONGLONG Start = max(Total, Length - (LONGLONG)sizeof(Sample));

            memcpy(Sample + (Start - (Length - sizeof(Sample))), Buffer + (Start - Total), Total + Bytes - Start);
        }
    }

    Io.Status = STATUS_PENDING;
    Io.Information = MAXULONG_PTR;
    if (NtReadFile(First, NULL, NULL, NULL, &Io, Buffer, 1, NULL, NULL) != STATUS_END_OF_FILE ||
        Io.Status != STATUS_END_OF_FILE || Io.Information || !CheckPosition(Second, 0))
    {
        return FALSE;
    }

    if (NtReadFile(First, NULL, NULL, NULL, &Io, Buffer, 0, NULL, NULL) != STATUS_SUCCESS ||
        Io.Status != STATUS_SUCCESS || Io.Information || !CheckPosition(First, Length))
    {
        return FALSE;
    }
    Offset.QuadPart = Length - sizeof(Sample);
    if (NtReadFile(Second, NULL, NULL, NULL, &Io, Buffer, 3, &Offset, NULL) != STATUS_SUCCESS ||
        Io.Status != STATUS_SUCCESS || Io.Information != 3 || memcmp(Buffer, Sample, 3) ||
        !CheckPosition(Second, Offset.QuadPart + 3))
    {
        return FALSE;
    }
    Offset.HighPart = -1;
    Offset.LowPart = FILE_USE_FILE_POINTER_POSITION;
    Buffer[5] = 0x5a;
    if (NtReadFile(Second, NULL, NULL, NULL, &Io, Buffer, 8, &Offset, NULL) != STATUS_SUCCESS ||
        Io.Status != STATUS_SUCCESS || Io.Information != 5 || memcmp(Buffer, Sample + 3, 5) ||
        Buffer[5] != 0x5a || !CheckPosition(Second, Length))
    {
        return FALSE;
    }
    Offset.QuadPart = 0;
    return NtReadFile(Second, NULL, NULL, NULL, &Io, Buffer, 2, &Offset, NULL) == STATUS_SUCCESS &&
           Io.Status == STATUS_SUCCESS && Io.Information == 2 && Buffer[0] == 'M' && Buffer[1] == 'Z' &&
           CheckPosition(Second, 2) && CheckPosition(First, Length);
}

static NTSTATUS
QueryAttributes(PCWSTR Path, PFILE_BASIC_INFORMATION Info)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    memset(Info, 0xcc, sizeof(*Info));
    return NtQueryAttributesFile(&Attributes, Info);
}

static BOOLEAN
IsUntouched(const FILE_BASIC_INFORMATION *Info)
{
    const UCHAR *Bytes = (const UCHAR *)Info;
    ULONG Index;

    for (Index = 0; Index < sizeof(*Info); ++Index)
    {
        if (Bytes[Index] != 0xcc)
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN
CheckBootAttributes(VOID)
{
    FILE_BASIC_INFORMATION File, Alias, Directory, Missing;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\??\\C:\\LiberNT\\System32\\smss.exe");
    OBJECT_ATTRIBUTES Attributes;

    if (QueryAttributes(L"\\??\\C:\\LiberNT\\System32\\smss.exe", &File) != STATUS_SUCCESS ||
        File.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_NORMAL) || !File.FileAttributes ||
        File.CreationTime.QuadPart <= 0 || File.LastAccessTime.QuadPart <= 0 ||
        File.LastWriteTime.QuadPart <= 0 || File.ChangeTime.QuadPart)
    {
        return FALSE;
    }
    if (QueryAttributes(L"\\SystemRoot\\system32\\SMSS.EXE", &Alias) != STATUS_SUCCESS ||
        Alias.CreationTime.QuadPart != File.CreationTime.QuadPart ||
        Alias.LastAccessTime.QuadPart != File.LastAccessTime.QuadPart ||
        Alias.LastWriteTime.QuadPart != File.LastWriteTime.QuadPart ||
        Alias.ChangeTime.QuadPart != File.ChangeTime.QuadPart || Alias.FileAttributes != File.FileAttributes ||
        QueryAttributes(L"\\??\\c:\\LiberNT\\System32", &Directory) != STATUS_SUCCESS ||
        Directory.FileAttributes != FILE_ATTRIBUTE_DIRECTORY || Directory.ChangeTime.QuadPart ||
        Directory.LastWriteTime.QuadPart <= 0)
    {
        return FALSE;
    }
    if (QueryAttributes(L"\\??\\C:\\LiberNT\\System32\\missing.exe", &Missing) != STATUS_OBJECT_NAME_NOT_FOUND ||
        !IsUntouched(&Missing) ||
        QueryAttributes(L"\\??\\C:\\LiberNT\\Missing\\smss.exe", &Missing) != STATUS_OBJECT_PATH_NOT_FOUND ||
        !IsUntouched(&Missing) ||
        QueryAttributes(L"\\??\\C:\\LiberNT\\System32\\smss.exe\\smss.exe", &Missing) != STATUS_OBJECT_PATH_NOT_FOUND ||
        !IsUntouched(&Missing))
    {
        return FALSE;
    }
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtQueryAttributesFile(&Attributes, (PFILE_BASIC_INFORMATION)(ULONG_PTR)-8) == STATUS_ACCESS_VIOLATION &&
           NtQueryAttributesFile(&Attributes, (PFILE_BASIC_INFORMATION)&SharedUserData->NtSystemRoot) ==
               STATUS_ACCESS_VIOLATION &&
           NtQueryAttributesFile((POBJECT_ATTRIBUTES)(ULONG_PTR)-8, &Missing) == STATUS_ACCESS_VIOLATION &&
           IsUntouched(&Missing);
}

NTSTATUS
CheckBootFiles(VOID)
{
    PVOID Buffer = NULL;
    SIZE_T Size = PAGE_SIZE + 2;
    HANDLE First = NULL, Second = NULL;
    NTSTATUS Status;

    if (!CheckBootAttributes())
        return STATUS_OBJECT_TYPE_MISMATCH;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Buffer, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = OpenImage(L"\\SystemRoot\\System32\\nonexistent.exe", &First);
    if (Status != STATUS_OBJECT_NAME_NOT_FOUND || First)
        Status = STATUS_DATA_ERROR;
    else
        Status = OpenImage(L"\\SystemRoot\\System32\\smss.exe", &First);
    if (NT_SUCCESS(Status))
        Status = OpenImage(L"\\systemroot\\system32\\SMSS.EXE", &Second);
    if (NT_SUCCESS(Status) && (First == Second || !CheckReads(First, Second, Buffer, PAGE_SIZE + 1)))
        Status = STATUS_DATA_ERROR;
    if (Second && !NT_SUCCESS(NtClose(Second)))
        Status = STATUS_HANDLE_NOT_CLOSABLE;
    if (First && !NT_SUCCESS(NtClose(First)))
        Status = STATUS_HANDLE_NOT_CLOSABLE;
    Size = 0;
    if (!NT_SUCCESS(NtFreeVirtualMemory(NtCurrentProcess(), &Buffer, &Size, MEM_RELEASE)))
        Status = STATUS_UNABLE_TO_FREE_VM;
    return Status;
}
