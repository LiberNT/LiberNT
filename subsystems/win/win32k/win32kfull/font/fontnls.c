/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Code page tables of the font engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"
#include <ntstrsafe.h>

#define W32K_FONT_CODE_PAGES 32
#define W32K_FONT_NLS_MAX_SIZE (4 * 1024 * 1024)

NTSYSAPI extern USHORT NlsAnsiCodePage;
NTSYSAPI extern USHORT NlsOemCodePage;

CPTABLEINFO ansi_cp;
CPTABLEINFO oem_cp;

static CPTABLEINFO W32kFontUtf8Table = { CP_UTF8 };
static CPTABLEINFO W32kFontTables[W32K_FONT_CODE_PAGES];
static PVOID W32kFontTableData[W32K_FONT_CODE_PAGES];
static ERESOURCE W32kFontNlsLock;
static BOOLEAN W32kFontNlsReady;

/* The code page tables serve every session; the session driver entry starts one session at a time */
NTSTATUS
W32kFontNlsInitialize(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    if (W32kFontNlsReady)
        return STATUS_SUCCESS;

    Status = ExInitializeResourceLite(&W32kFontNlsLock);
    if (NT_SUCCESS(Status))
        W32kFontNlsReady = TRUE;
    return Status;
}

static
PVOID
W32kFontReadNlsFile(
    _In_ USHORT CodePage)
{
    FILE_STANDARD_INFORMATION Standard;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Path;
    IO_STATUS_BLOCK Io;
    WCHAR Buffer[64];
    HANDLE File;
    NTSTATUS Status;
    PVOID Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\SystemRoot\\System32\\c_%u.nls", CodePage);
    if (!NT_SUCCESS(Status))
        return NULL;
    RtlInitUnicodeString(&Path, Buffer);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ZwQueryInformationFile(File, &Io, &Standard, sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status) || Standard.EndOfFile.QuadPart < (LONGLONG)(4 * sizeof(USHORT)) ||
        Standard.EndOfFile.QuadPart > W32K_FONT_NLS_MAX_SIZE)
    {
        ZwClose(File);
        return NULL;
    }
    Data = ExAllocatePoolZero(PagedPool, (SIZE_T)Standard.EndOfFile.QuadPart, W32K_FONT_TAG);
    if (Data == NULL)
    {
        ZwClose(File);
        return NULL;
    }
    Status = ZwReadFile(File, NULL, NULL, NULL, &Io, Data, (ULONG)Standard.EndOfFile.QuadPart, NULL, NULL);
    ZwClose(File);
    if (!NT_SUCCESS(Status) || Io.Information != (ULONG_PTR)Standard.EndOfFile.QuadPart)
    {
        ExFreePoolWithTag(Data, W32K_FONT_TAG);
        return NULL;
    }
    return Data;
}

static
CPTABLEINFO *
W32kFontFindTableLocked(
    _In_ WORD CodePage)
{
    ULONG Index;
    PVOID Data;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&W32kFontNlsLock));
    for (Index = 0; Index < W32K_FONT_CODE_PAGES && W32kFontTables[Index].CodePage != 0; Index++)
    {
        if (W32kFontTables[Index].CodePage == CodePage)
            return &W32kFontTables[Index];
    }
    if (Index == W32K_FONT_CODE_PAGES)
    {
        ERR("no room for code page %u\n", CodePage);
        return NULL;
    }
    Data = W32kFontReadNlsFile(CodePage);
    if (Data == NULL)
        return NULL;
    ASSERT(W32kFontTableData[Index] == NULL);
    W32kFontTableData[Index] = Data;
    RtlInitCodePageTable(Data, &W32kFontTables[Index]);
    ASSERT(W32kFontTables[Index].CodePage == CodePage);
    return &W32kFontTables[Index];
}

CPTABLEINFO *
get_cptable(
    WORD cp)
{
    CPTABLEINFO *Table;

    if (cp == CP_ACP)
        return &ansi_cp;
    if (cp == CP_OEMCP)
        return &oem_cp;
    if (cp == CP_UTF8)
        return &W32kFontUtf8Table;
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&W32kFontNlsLock, TRUE);
    Table = W32kFontFindTableLocked(cp);
    ExReleaseResourceLite(&W32kFontNlsLock);
    KeLeaveCriticalRegion();
    return Table;
}

VOID
W32kFontInitCodePages(VOID)
{
    CPTABLEINFO *Table;

    Table = get_cptable(NlsAnsiCodePage);
    if (Table != NULL)
        ansi_cp = *Table;
    else
        ERR("no table for the ANSI code page %u\n", NlsAnsiCodePage);
    Table = get_cptable(NlsOemCodePage);
    if (Table != NULL)
        oem_cp = *Table;
    else
        ERR("no table for the OEM code page %u\n", NlsOemCodePage);
}

DWORD
win32u_wctomb(
    CPTABLEINFO *info,
    char *dst,
    DWORD dstlen,
    const WCHAR *src,
    DWORD srclen)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    ULONG Written = 0;

    if (info->CodePage == CP_UTF8)
        Status = RtlUnicodeToUTF8N(dst, dstlen, &Written, src, srclen * sizeof(WCHAR));
    else if (info->CodePage != 0)
        Status = RtlUnicodeToCustomCPN(info, dst, dstlen, &Written, (PWCH)src, srclen * sizeof(WCHAR));
    return NT_SUCCESS(Status) ? Written : 0;
}

DWORD
win32u_wctomb_size(
    CPTABLEINFO *info,
    const WCHAR *src,
    DWORD srclen)
{
    ULONG Size = 0;

    if (info->CodePage == CP_UTF8)
        return NT_SUCCESS(RtlUnicodeToUTF8N(NULL, 0, &Size, src, srclen * sizeof(WCHAR))) ? Size : 0;
    if (info->DBCSCodePage)
    {
        const WCHAR *Table = info->WideCharTable;

        for (Size = srclen; srclen != 0; srclen--, src++)
        {
            if (Table[*src] & 0xff00)
                Size++;
        }
        return Size;
    }
    return srclen;
}

DWORD
win32u_mbtowc(
    CPTABLEINFO *info,
    WCHAR *dst,
    DWORD dstlen,
    const char *src,
    DWORD srclen)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    ULONG Written = 0;

    if (info->CodePage == CP_UTF8)
        Status = RtlUTF8ToUnicodeN(dst, dstlen * sizeof(WCHAR), &Written, src, srclen);
    else if (info->CodePage != 0)
        Status = RtlCustomCPToUnicodeN(info, dst, dstlen * sizeof(WCHAR), &Written, (PCH)src, srclen);
    return NT_SUCCESS(Status) ? Written / sizeof(WCHAR) : 0;
}

DWORD
win32u_mbtowc_size(
    CPTABLEINFO *info,
    const char *src,
    DWORD srclen)
{
    ULONG Size = 0;

    if (info->CodePage == CP_UTF8)
        return NT_SUCCESS(RtlUTF8ToUnicodeN(NULL, 0, &Size, src, srclen)) ? Size / sizeof(WCHAR) : 0;
    if (info->DBCSCodePage)
    {
        for (Size = 0; srclen != 0; srclen--, src++, Size++)
        {
            if (info->DBCSOffsets[(UCHAR)*src] && srclen > 1)
            {
                src++;
                srclen--;
            }
        }
        return Size;
    }
    return srclen;
}
