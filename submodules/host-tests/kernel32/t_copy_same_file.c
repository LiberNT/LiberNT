/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When the source and the destination of CopyFile are the same file
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/copy.c"
#include <hostcheck.h>

#define READS(Access) (((Access) & (GENERIC_READ | FILE_READ_DATA)) != 0)

typedef struct { LONGLONG Number; ULONG Serial; BOOL Private; } CONTENT;
typedef struct { CONTENT *Of; DWORD Access, Share; } OPENED;

static CONTENT File = { 42, 7 }, Snapshot = { 42, 7 }, Other = { 43, 7 }, Elsewhere = { 42, 8 }, Private = { 42, 7, TRUE };
static const struct { PCWSTR Name; CONTENT *Of; } Names[] =
{
    { L"file", &File }, { L"link", &File }, { L"snapshot", &Snapshot }, { L"other", &Other },
    { L"elsewhere", &Elsewhere }, { L"private", &Private },
};
static OPENED Opens[4];

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    CONTENT *Of = NULL;
    ULONG i;

    HOST_CHECK(Disposition == OPEN_EXISTING);
    for (i = 0; i < ARRAYSIZE(Names); i++)
        if (wcscmp(Names[i].Name, Name) == 0)
            Of = Names[i].Of;
    if (Of == NULL || (Of->Private && READS(Access)))
        return INVALID_HANDLE_VALUE;
    for (i = 0; i < ARRAYSIZE(Opens); i++)
        if (Opens[i].Of == Of && ((READS(Access) && !(Opens[i].Share & FILE_SHARE_READ)) ||
                                  (READS(Opens[i].Access) && Access != 0 && !(Share & FILE_SHARE_READ))))
            return INVALID_HANDLE_VALUE;
    for (i = 0; Opens[i].Of != NULL; i++)
        ;
    Opens[i].Of = Of;
    Opens[i].Access = Access;
    Opens[i].Share = Share;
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
    HOST_CHECK(Class == FileInternalInformation && Length == sizeof(FILE_INTERNAL_INFORMATION));
    ((PFILE_INTERNAL_INFORMATION)Buffer)->IndexNumber.QuadPart = ((OPENED *)Handle)->Of->Number;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                            FS_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FileFsVolumeInformation);
    ((PFILE_FS_VOLUME_INFORMATION)Buffer)->VolumeSerialNumber = ((OPENED *)Handle)->Of->Serial;
    return STATUS_SUCCESS;
}

int main(void)
{
    /* a snapshot and a copy of a whole disk have the numbers of the file, but they are other files */
    static const struct { PCWSTR Source, Destination; BOOL Same; } Cases[] =
    {
        { L"file", L"file", TRUE }, { L"file", L"link", TRUE }, { L"link", L"file", TRUE },
        { L"snapshot", L"file", FALSE }, { L"file", L"snapshot", FALSE }, { L"snapshot", L"snapshot", TRUE },
        { L"file", L"other", FALSE }, { L"file", L"elsewhere", FALSE }, { L"file", L"missing", FALSE },
        /* it cannot be told: the file is left alone */
        { L"file", L"private", TRUE },
    };
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        HANDLE Source = CreateFileW(Cases[i].Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    NULL, OPEN_EXISTING, 0, NULL);

        HOST_CHECK(Source != INVALID_HANDLE_VALUE);
        HOST_CHECK_MSG(BasepIsSameDestination(Source, Cases[i].Destination) == Cases[i].Same, "case %u", i);
        NtClose(Source);
        for (j = 0; j < ARRAYSIZE(Opens); j++)
            HOST_CHECK(Opens[j].Of == NULL);
    }
    return HOST_CHECK_DONE();
}
