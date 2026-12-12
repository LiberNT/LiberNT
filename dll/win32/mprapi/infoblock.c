/*
 * PROJECT:     LiberNT Multi-Protocol Router API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Router information block helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winerror.h"
#include "mprapi.h"
#include "rtinfo.h"

#define INFO_HEADER_SIZE FIELD_OFFSET(RTR_INFO_BLOCK_HEADER, TocEntry)

static ULONGLONG
AlignInfoLength(ULONGLONG Length)
{
    return (Length + ALIGN_SHIFT) & ~(ULONGLONG)ALIGN_SHIFT;
}

static PRTR_TOC_ENTRY
FindInfoEntry(PRTR_INFO_BLOCK_HEADER Header, DWORD Type)
{
    ULONG Index;

    for (Index = 0; Index < Header->TocEntriesCount; Index++)
    {
        if (Header->TocEntry[Index].InfoType == Type)
            return &Header->TocEntry[Index];
    }
    return NULL;
}

static DWORD
BuildInfoHeader(PRTR_INFO_BLOCK_HEADER Header, PRTR_TOC_ENTRY Skip, const RTR_TOC_ENTRY *Append, const BYTE *Data,
                LPVOID *NewHeader)
{
    PRTR_INFO_BLOCK_HEADER New;
    ULONGLONG Total, Offset, Length;
    ULONG Entries, Index, Next = 0;

    Entries = Header->TocEntriesCount - (Skip ? 1 : 0) + (Append ? 1 : 0);
    Total = AlignInfoLength(INFO_HEADER_SIZE + (ULONGLONG)Entries * sizeof(RTR_TOC_ENTRY));
    Offset = Total;
    for (Index = 0; Index < Header->TocEntriesCount; Index++)
    {
        if (&Header->TocEntry[Index] != Skip)
            Total += AlignInfoLength((ULONGLONG)Header->TocEntry[Index].InfoSize * Header->TocEntry[Index].Count);
    }
    if (Append)
        Total += AlignInfoLength((ULONGLONG)Append->InfoSize * Append->Count);
    if (Total > MAXDWORD)
        return ERROR_INVALID_PARAMETER;

    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Total);
    if (!New)
        return ERROR_NOT_ENOUGH_MEMORY;
    New->Version = Header->Version;
    New->Size = (ULONG)Total;
    New->TocEntriesCount = Entries;
    for (Index = 0; Index <= Header->TocEntriesCount; Index++)
    {
        const RTR_TOC_ENTRY *Entry;
        const BYTE *Source;

        if (Index < Header->TocEntriesCount)
        {
            Entry = &Header->TocEntry[Index];
            if (Entry == Skip)
                continue;
            Source = (const BYTE *)Header + Entry->Offset;
        }
        else
        {
            if (!Append)
                break;
            Entry = Append;
            Source = Data;
        }
        Length = (ULONGLONG)Entry->InfoSize * Entry->Count;
        New->TocEntry[Next] = *Entry;
        New->TocEntry[Next].Offset = (ULONG)Offset;
        if (Length)
            CopyMemory((BYTE *)New + Offset, Source, (SIZE_T)Length);
        Offset += AlignInfoLength(Length);
        Next++;
    }
    *NewHeader = New;
    return NO_ERROR;
}

DWORD WINAPI
MprInfoCreate(DWORD dwVersion, LPVOID *lplpNewHeader)
{
    PRTR_INFO_BLOCK_HEADER Header;

    if (!lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    Header = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, INFO_HEADER_SIZE);
    if (!Header)
        return ERROR_NOT_ENOUGH_MEMORY;
    Header->Version = dwVersion;
    Header->Size = INFO_HEADER_SIZE;
    *lplpNewHeader = Header;
    return NO_ERROR;
}

DWORD WINAPI
MprInfoDelete(LPVOID lpHeader)
{
    if (!lpHeader)
        return ERROR_INVALID_PARAMETER;
    HeapFree(GetProcessHeap(), 0, lpHeader);
    return NO_ERROR;
}

DWORD WINAPI
MprInfoRemoveAll(LPVOID lpHeader, LPVOID *lplpNewHeader)
{
    if (!lpHeader || !lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    return MprInfoCreate(((PRTR_INFO_BLOCK_HEADER)lpHeader)->Version, lplpNewHeader);
}

DWORD WINAPI
MprInfoDuplicate(LPVOID lpHeader, LPVOID *lplpNewHeader)
{
    PRTR_INFO_BLOCK_HEADER Header = lpHeader;
    LPVOID New;

    if (!Header || !lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    New = HeapAlloc(GetProcessHeap(), 0, Header->Size);
    if (!New)
        return ERROR_NOT_ENOUGH_MEMORY;
    CopyMemory(New, Header, Header->Size);
    *lplpNewHeader = New;
    return NO_ERROR;
}

DWORD WINAPI
MprInfoBlockAdd(LPVOID lpHeader, DWORD dwInfoType, DWORD dwItemSize, DWORD dwItemCount, LPBYTE lpItemData,
                LPVOID *lplpNewHeader)
{
    RTR_TOC_ENTRY Entry;

    if (!lpHeader || !lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    if (FindInfoEntry(lpHeader, dwInfoType))
        return ERROR_INVALID_PARAMETER;
    if (!lpItemData && dwItemSize && dwItemCount)
        return ERROR_INVALID_PARAMETER;
    Entry.InfoType = dwInfoType;
    Entry.InfoSize = dwItemSize;
    Entry.Count = dwItemCount;
    Entry.Offset = 0;
    return BuildInfoHeader(lpHeader, NULL, &Entry, lpItemData, lplpNewHeader);
}

DWORD WINAPI
MprInfoBlockRemove(LPVOID lpHeader, DWORD dwInfoType, LPVOID *lplpNewHeader)
{
    PRTR_TOC_ENTRY Entry;

    if (!lpHeader || !lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    *lplpNewHeader = NULL;
    Entry = FindInfoEntry(lpHeader, dwInfoType);
    if (!Entry)
        return ERROR_INVALID_PARAMETER;
    return BuildInfoHeader(lpHeader, Entry, NULL, NULL, lplpNewHeader);
}

DWORD WINAPI
MprInfoBlockSet(LPVOID lpHeader, DWORD dwInfoType, DWORD dwItemSize, DWORD dwItemCount, LPBYTE lpItemData,
                LPVOID *lplpNewHeader)
{
    RTR_TOC_ENTRY Replacement;
    PRTR_TOC_ENTRY Entry;

    if (!lpHeader || !lplpNewHeader)
        return ERROR_INVALID_PARAMETER;
    *lplpNewHeader = NULL;
    Entry = FindInfoEntry(lpHeader, dwInfoType);
    if (!Entry || (!lpItemData && dwItemSize && dwItemCount))
        return ERROR_INVALID_PARAMETER;
    Replacement.InfoType = dwInfoType;
    Replacement.InfoSize = dwItemSize;
    Replacement.Count = dwItemCount;
    Replacement.Offset = 0;
    return BuildInfoHeader(lpHeader, Entry, &Replacement, lpItemData, lplpNewHeader);
}

DWORD WINAPI
MprInfoBlockFind(LPVOID lpHeader, DWORD dwInfoType, LPDWORD lpdwItemSize, LPDWORD lpdwItemCount,
                 LPBYTE *lplpItemData)
{
    PRTR_TOC_ENTRY Entry;

    if (!lpHeader)
        return ERROR_INVALID_PARAMETER;
    Entry = FindInfoEntry(lpHeader, dwInfoType);
    if (!Entry)
        return ERROR_NOT_FOUND;
    if (lpdwItemSize)
        *lpdwItemSize = Entry->InfoSize;
    if (lpdwItemCount)
        *lpdwItemCount = Entry->Count;
    if (lplpItemData)
        *lplpItemData = (LPBYTE)lpHeader + Entry->Offset;
    return NO_ERROR;
}

DWORD WINAPI
MprInfoBlockQuerySize(LPVOID lpHeader)
{
    if (!lpHeader)
        return 0;
    return ((PRTR_INFO_BLOCK_HEADER)lpHeader)->Size;
}
