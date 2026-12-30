/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Router information block definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _RTINFO_H_
#define _RTINFO_H_

#define ALIGN_SIZE          0x00000008
#define ALIGN_SHIFT         (ALIGN_SIZE - 0x00000001)
#define ALIGN_MASK_POINTER  (~(UINT_PTR)ALIGN_SHIFT)
#define ALIGN_MASK_LENGTH   (~ALIGN_SHIFT)
#define ALIGN_MASK          (~ALIGN_SHIFT)

#define ALIGN_POINTER(ptr) {                                \
    (ptr) = (PVOID)((DWORD_PTR)(ptr) + ALIGN_SHIFT);        \
    (ptr) = (PVOID)((DWORD_PTR)(ptr) & ALIGN_MASK_POINTER); \
}

#define ALIGN_LENGTH(length) {                              \
    (length) = (DWORD)((length) + ALIGN_SHIFT);             \
    (length) = (DWORD)((length) & ALIGN_MASK_LENGTH);       \
}

typedef struct _RTR_TOC_ENTRY
{
    ULONG InfoType;
    ULONG InfoSize;
    ULONG Count;
    ULONG Offset;
} RTR_TOC_ENTRY, *PRTR_TOC_ENTRY;

#define RTR_INFO_BLOCK_VERSION 1

typedef struct _RTR_INFO_BLOCK_HEADER
{
    ULONG Version;
    ULONG Size;
    ULONG TocEntriesCount;
    RTR_TOC_ENTRY TocEntry[1];
} RTR_INFO_BLOCK_HEADER, *PRTR_INFO_BLOCK_HEADER;

#define GetInfoFromTocEntry(hdr, toc) \
    (((toc)->Offset < (hdr)->Size) ? ((PVOID)(((PBYTE)(hdr)) + (toc)->Offset)) : NULL)

#endif /* _RTINFO_H_ */
