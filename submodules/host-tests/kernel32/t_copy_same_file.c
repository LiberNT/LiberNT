/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CopyFileEx over the file that is copied, and without buffering
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/copyrestart.c"
#include "dll/win32/kernel32/client/file/copying.c"
#include <hostcheck.h>

static PEB Peb;
static TEB Teb = { .NtTib.Self = &Teb.NtTib, .ProcessEnvironmentBlock = &Peb };
VOID HostUseProcessorBlock(PVOID Block);

#define ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

typedef struct { LONGLONG Number; ULONG Serial; char Data[16]; } CONTENT;
typedef struct { CONTENT *Of; DWORD Needs, Share; ULONG At; PCWSTR Name; } OPENED;

/* a snapshot has the numbers of the file it was taken of, and so has a stream of the file */
static CONTENT File, Stream, Snapshot, Other, New;
static const struct { PCWSTR Name; CONTENT *Of; PCWSTR Opened; } Names[] =
{
    { L"file", &File }, { L"link", &File }, { L"snapshot", &Snapshot }, { L"other", &Other }, { L"new", &New },
    { L"file:s", &Stream }, { L"link:s", &Stream }, { L"symlink", &Stream, L"\\folder\\file:s" },
};
static OPENED Opens[4];
static DWORD LastError;
static ULONG Sector, ShortRead, Deletes;

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI BaseSetLastNTError(NTSTATUS Status) { return LastError = ERROR_GEN_FAILURE; }
BOOL WINAPI SetFileAttributesW(LPCWSTR Name, DWORD Attributes) { return TRUE; }
PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return calloc(1, Size); }
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block) { free(Block); return TRUE; }
NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
NTSTATUS BasepReadReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER *Data) { return STATUS_NOT_A_REPARSE_POINT; }
NTSTATUS BasepWriteReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER Data) { return STATUS_NOT_A_REPARSE_POINT; }
NTSTATUS BasepDeleteByHandle(HANDLE Handle) { Deletes++; return STATUS_SUCCESS; }
DWORD WINAPI GetFileAttributesW(LPCWSTR Name) { return INVALID_FILE_ATTRIBUTES; }
NTSTATUS NTAPI NtFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb) { return STATUS_SUCCESS; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    DWORD Needs = (Access & GENERIC_READ ? FILE_SHARE_READ : 0) | (Access & GENERIC_WRITE ? FILE_SHARE_WRITE : 0) |
                  (Access & DELETE ? FILE_SHARE_DELETE : 0);
    CONTENT *Of = NULL;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        if (wcscmp(Names[i].Name, Name) == 0)
        {
            Of = Names[i].Of;
            Name = Names[i].Opened ? Names[i].Opened : Names[i].Name;
            break;
        }
    }
    HOST_CHECK(Of != NULL && (Disposition == OPEN_EXISTING || Disposition == CREATE_ALWAYS));
    LastError = ERROR_SHARING_VIOLATION;
    for (i = 0; i < ARRAYSIZE(Opens); i++)
        if (Opens[i].Of == Of && Needs != 0 && Opens[i].Needs != 0 && ((Needs & ~Opens[i].Share) || (Opens[i].Needs & ~Share)))
            return INVALID_HANDLE_VALUE;
    LastError = NO_ERROR;
    if (Disposition == CREATE_ALWAYS)
        Of->Data[0] = 0;
    for (i = 0; Opens[i].Of != NULL; i++)
        ;
    Opens[i] = (OPENED){ Of, Needs, Share, 0, Name };
    return &Opens[i];
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    ((OPENED *)Handle)->Of = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    memset(Buffer, 0, Length);
    if (Class == FileInternalInformation)
        ((PFILE_INTERNAL_INFORMATION)Buffer)->IndexNumber.QuadPart = ((OPENED *)Handle)->Of->Number;
    else if (Class == FileStandardInformation)
        ((PFILE_STANDARD_INFORMATION)Buffer)->EndOfFile.QuadPart = strlen(((OPENED *)Handle)->Of->Data);
    else if (Class == FileNameInformation)
    {
        PFILE_NAME_INFORMATION Name = Buffer;

        Name->FileNameLength = (ULONG)(wcslen(((OPENED *)Handle)->Name) * sizeof(WCHAR));
        HOST_CHECK(FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Name->FileNameLength <= Length);
        memcpy(Name->FileName, ((OPENED *)Handle)->Name, Name->FileNameLength);
    }
    else
        HOST_CHECK(Class == FileBasicInformation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(((OPENED *)Handle)->Needs & FILE_SHARE_WRITE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                            FS_INFORMATION_CLASS Class)
{
    memset(Buffer, 0, Length);
    if (Class == FileFsSizeInformation)
    {
        ((PFILE_FS_SIZE_INFORMATION)Buffer)->BytesPerSector = Sector;
        return STATUS_SUCCESS;
    }
    if (Class == FileFsAttributeInformation)
        return STATUS_SUCCESS;
    if (Class == FileFsDeviceInformation)
    {
        ((PFILE_FS_DEVICE_INFORMATION)Buffer)->DeviceType = FILE_DEVICE_DISK;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Class == FileFsVolumeInformation);
    ((PFILE_FS_VOLUME_INFORMATION)Buffer)->VolumeSerialNumber = ((OPENED *)Handle)->Of->Serial;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtAllocateVirtualMemory(HANDLE Process, PVOID *Address, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type, ULONG Protect)
{
    static UCHAR Region[0x100000];

    HOST_CHECK(*Size <= sizeof(Region));
    *Address = Region;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFreeVirtualMemory(HANDLE Process, PVOID *Address, PSIZE_T Size, ULONG Type) { return STATUS_SUCCESS; }

NTSTATUS NTAPI NtReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                          ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    OPENED *Opened = Handle;
    ULONG Left = (ULONG)strlen(Opened->Of->Data) - Opened->At;

    HOST_CHECK_MSG(Length <= 0x100000, "sector %u: a read of %u bytes into the buffer of the copy", Sector, Length);
    HOST_CHECK_MSG(Sector == 0 || Sector <= 8 || Length % 512 == 0, "sector %u: a read of %u bytes", Sector, Length);
    /* without buffering, a read starts on a sector */
    if (Sector != 0 && Sector <= 8 && Opened->At % Sector != 0)
        return STATUS_INVALID_PARAMETER;
    if (ShortRead != 0 && Left > ShortRead)
    {
        Left = ShortRead;
        ShortRead = 0;
    }
    Iosb->Information = Length < Left ? Length : Left;
    memcpy(Buffer, Opened->Of->Data + Opened->At, Iosb->Information);
    Opened->At += (ULONG)Iosb->Information;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    OPENED *Opened = Handle;

    HOST_CHECK(Opened->At + Length < sizeof(Opened->Of->Data));
    memcpy(Opened->Of->Data + Opened->At, Buffer, Length);
    Opened->At += Length;
    Opened->Of->Data[Opened->At] = 0;
    Iosb->Information = Length;
    return STATUS_SUCCESS;
}

static void CopyUnbuffered(ULONG BytesPerSector, ULONG First, BOOL Expected)
{
    BOOL Copied;

    Sector = BytesPerSector;
    ShortRead = First;
    Deletes = 0;
    File = (CONTENT){ 42, 7, "yesterday" };
    Other = (CONTENT){ 43, 7, "other" };
    Copied = CopyFileExW(L"file", L"other", NULL, NULL, NULL, COPY_FILE_NO_BUFFERING);
    HOST_CHECK_MSG(Copied == Expected, "sector %u, first read %u: copied %d", BytesPerSector, First, Copied);
    HOST_CHECK_MSG(!Expected || strcmp(Other.Data, File.Data) == 0, "sector %u, first read %u: the destination is '%s'",
                   BytesPerSector, First, Other.Data);
    HOST_CHECK_MSG(Deletes == !Expected, "sector %u, first read %u: %u deletes", BytesPerSector, First, Deletes);
}

int main(void)
{
    static const struct { PCWSTR From, To, Held; DWORD Access, Share; BOOL Copied; } Cases[] =
    {
        { L"file", L"file" }, { L"file", L"link" }, { L"link", L"file" }, { L"snapshot", L"snapshot" },
        { L"file", L"other", .Copied = TRUE }, { L"file", L"new", .Copied = TRUE },
        { L"snapshot", L"file", .Copied = TRUE },
        /* somebody has the destination open: it depends on whether he lets it be written */
        { L"snapshot", L"file", L"file", GENERIC_READ, ALL, TRUE },
        { L"snapshot", L"file", L"file", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, TRUE },
        { L"snapshot", L"file", L"file", GENERIC_WRITE, ALL, TRUE },
        { L"snapshot", L"file", L"file", GENERIC_READ, FILE_SHARE_READ, FALSE },
        { L"snapshot", L"file", L"file", GENERIC_READ, 0, FALSE },
        /* somebody writes to the source, so it has to be opened for all */
        { L"file", L"other", L"file", GENERIC_WRITE, ALL, TRUE },
        { L"snapshot", L"file", L"snapshot", GENERIC_WRITE, ALL, TRUE },
        { L"snapshot", L"file", L"snapshot", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, TRUE },
        { L"snapshot", L"file", L"snapshot", GENERIC_WRITE, FILE_SHARE_READ, TRUE },
        /* and then the copy must not empty the file it reads */
        { L"file", L"file", L"file", GENERIC_WRITE, ALL, FALSE },
        { L"file", L"link", L"file", GENERIC_WRITE, ALL, FALSE },
        { L"link", L"file", L"file", GENERIC_WRITE, ALL, FALSE },
        { L"file", L"file", L"file", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, FALSE },
        { L"file", L"link", L"file", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, FALSE },
        { L"link", L"file", L"file", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, FALSE },
        { L"file", L"link", L"file", GENERIC_READ, ALL, FALSE },
        /* emptying a file takes its streams away, and so does deleting it after a copy that fails */
        { L"file:s", L"file" }, { L"file:s", L"link" }, { L"link:s", L"file" }, { L"symlink", L"file" }, { L"file", L"file:s" },
        { L"file:s", L"file", L"file:s", GENERIC_READ, ALL, FALSE }, { L"file:s", L"file", L"file:s", GENERIC_WRITE, ALL, FALSE },
        { L"file:s", L"other", .Copied = TRUE }, { L"other", L"file:s", .Copied = TRUE }, { L"symlink", L"other", .Copied = TRUE },
    };
    ULONG i, j;

    HostUseProcessorBlock(&Teb);
    /* the sector size is what the disk or the server says */
    CopyUnbuffered(512, 0, TRUE);
    CopyUnbuffered(4096, 0, TRUE);
    CopyUnbuffered(0, 0, TRUE);
    CopyUnbuffered(3000, 0, TRUE);
    CopyUnbuffered(0x200000, 0, TRUE);
    CopyUnbuffered(0xFFFFFFFF, 0, TRUE);
    /* a read that stops between two sectors, with more of the file behind it, is not the end of the file */
    CopyUnbuffered(4, 4, TRUE);
    CopyUnbuffered(4, 3, FALSE);
    Sector = ShortRead = Deletes = 0;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        HANDLE Held = NULL;
        CONTENT *From = NULL, *To = NULL;
        char Source[16], Before[16];
        BOOL Copied;

        File = (CONTENT){ 42, 7, "today" };
        Stream = (CONTENT){ 42, 7, "stream" };
        Snapshot = (CONTENT){ 42, 7, "yesterday" };
        Other = (CONTENT){ 43, 7, "other" };
        New = (CONTENT){ 44, 7, "" };
        for (j = 0; j < ARRAYSIZE(Names); j++)
        {
            if (wcscmp(Names[j].Name, Cases[i].From) == 0)
                From = Names[j].Of;
            if (wcscmp(Names[j].Name, Cases[i].To) == 0)
                To = Names[j].Of;
        }
        strcpy(Source, From->Data);
        strcpy(Before, To->Data);
        if (Cases[i].Held)
            Held = CreateFileW(Cases[i].Held, Cases[i].Access, Cases[i].Share, NULL, OPEN_EXISTING, 0, NULL);
        HOST_CHECK(Held != INVALID_HANDLE_VALUE);
        LastError = NO_ERROR;
        Copied = CopyFileExW(Cases[i].From, Cases[i].To, NULL, NULL, NULL, 0);
        HOST_CHECK_MSG(Copied == Cases[i].Copied, "case %u: copied %d", i, Copied);
        HOST_CHECK_MSG(Cases[i].Copied || LastError == ERROR_SHARING_VIOLATION, "case %u: error %u", i, LastError);
        HOST_CHECK_MSG(strcmp(To->Data, Cases[i].Copied ? Source : Before) == 0, "case %u: the destination is '%s'", i, To->Data);
        HOST_CHECK_MSG(strcmp(From->Data, Source) == 0, "case %u: the source is '%s'", i, From->Data);
        if (Held)
            NtClose(Held);
        for (j = 0; j < ARRAYSIZE(Opens); j++)
            HOST_CHECK(Opens[j].Of == NULL);
    }
    return HOST_CHECK_DONE();
}
