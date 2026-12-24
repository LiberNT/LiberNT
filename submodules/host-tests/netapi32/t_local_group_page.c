/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page of local groups is never larger than its size can tell
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdlib.h>
#include <string.h>
#include "dll/win32/netapi32/local_group.c"
#include <hostcheck.h>

#define GROUPS 3

static HANDLE Server = &Server, Builtin = &Builtin, Account = &Account, Aliases[GROUPS];
static DWORD Sizes[GROUPS], PageSize;
static ULONG Count, Buffers;
static BOOL Building, Paged;

/* the size a buffer says it has can be larger than the memory behind it */
typedef struct { DWORD Size; ULONG Group; } HEADER;

NET_API_STATUS WINAPI NetApiBufferAllocate(DWORD Size, LPVOID *Buffer)
{
    HEADER *Header;

    /* the page itself: no memory for it, only its size counts */
    if (Buffers != 0 && !Building)
    {
        HOST_CHECK(!Paged);
        Paged = TRUE;
        PageSize = Size;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Header = calloc(1, sizeof(*Header) + Size);
    HOST_CHECK(Header != NULL);
    Header->Size = Building ? Sizes[Buffers - 1] : Size;
    Building = FALSE;
    Buffers++;
    *Buffer = Header + 1;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetApiBufferSize(LPVOID Buffer, LPDWORD Size)
{
    *Size = ((HEADER *)Buffer - 1)->Size;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Buffer)
{
    if (Buffer != NULL)
        free((HEADER *)Buffer - 1);
    return NERR_Success;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *Text, int Length) { return ""; }
HANDLE WINAPI GetProcessHeap(VOID) { return Server; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return malloc(Size); }
LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }

NTSTATUS NTAPI SamConnect(PUNICODE_STRING Name, PSAM_HANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    *Handle = Server;
    return STATUS_SUCCESS;
}

NTSTATUS OpenAccountDomain(SAM_HANDLE Handle, PUNICODE_STRING Name, ULONG Access, PSAM_HANDLE Domain)
{
    *Domain = Account;
    return STATUS_SUCCESS;
}

NTSTATUS OpenBuiltinDomain(SAM_HANDLE Handle, ULONG Access, PSAM_HANDLE Domain)
{
    *Domain = Builtin;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SamEnumerateAliasesInDomain(SAM_HANDLE Domain, PSAM_ENUMERATE_HANDLE Context, PVOID *Buffer, ULONG Length, PULONG Returned)
{
    PSAM_RID_ENUMERATION Found = calloc(GROUPS, sizeof(*Found));
    ULONG i;

    for (i = 0; i < Count; i++)
        Found[i].RelativeId = i;
    *Buffer = Found;
    *Returned = Domain == Builtin ? Count : 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SamOpenAlias(SAM_HANDLE Domain, ACCESS_MASK Access, ULONG Id, PSAM_HANDLE Alias)
{
    HOST_CHECK(Domain == Builtin && Id < Count);
    *Alias = &Aliases[Id];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SamQueryInformationAlias(SAM_HANDLE Alias, ALIAS_INFORMATION_CLASS Class, PVOID *Buffer)
{
    HOST_CHECK(Class == AliasGeneralInformation);
    *Buffer = calloc(1, sizeof(ALIAS_GENERAL_INFORMATION));
    Building = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SamFreeMemory(PVOID Buffer) { free(Buffer); return STATUS_SUCCESS; }
NTSTATUS NTAPI SamCloseHandle(SAM_HANDLE Handle) { return STATUS_SUCCESS; }

int main(void)
{
    static const struct { DWORD Sizes[GROUPS], Wanted, Page; } Cases[] =
    {
        /* all of them fit */
        { { 0x20, 0x30, 0x40 }, MAX_PREFERRED_LENGTH, 0x90 },
        { { 0x7FFFFFFF, 0x7FFFFFF0, 0x10 }, MAX_PREFERRED_LENGTH, 0xFFFFFFFF },
        /* the last one would not fit into a DWORD any more */
        { { 0x7FFFFFFF, 0x7FFFFFF0, 0x11 }, MAX_PREFERRED_LENGTH, 0xFFFFFFEF },
        { { 0x60000000, 0x60000000, 0x60000000 }, MAX_PREFERRED_LENGTH, 0xC0000000 },
        { { 0x80000000, 0x80000000 }, MAX_PREFERRED_LENGTH, 0x80000000 },
        { { 0xFFFFFFFF, 0x20 }, MAX_PREFERRED_LENGTH, 0xFFFFFFFF },
        /* a page may be up to 7 bytes larger than asked for, but that is no way around the limit */
        { { 0x80000000, 0x7FFFFFF8 }, 0xFFFFFFFE, 0xFFFFFFF8 },
        { { 0x80000000, 0x80000000 }, 0xFFFFFFFE, 0x80000000 },
        { { 0x80000000, 0x80000000 }, 0xFFFFFFF9, 0x80000000 },
    };
    ULONG Case;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        DWORD Read = 1, Total = 0;
        LPBYTE Buffer = (LPBYTE)1;
        DWORD_PTR Resume = 0;
        NET_API_STATUS Status;

        memcpy(Sizes, Cases[Case].Sizes, sizeof(Sizes));
        Count = Sizes[2] ? 3 : 2;
        Buffers = PageSize = 0;
        Building = Paged = FALSE;
        Status = NetLocalGroupEnum(NULL, 0, &Buffer, Cases[Case].Wanted, &Read, &Total, &Resume);
        HOST_CHECK_MSG(Paged && PageSize == Cases[Case].Page, "case %u: a page of 0x%x bytes instead of 0x%x", Case, PageSize, Cases[Case].Page);
        HOST_CHECK_MSG(Status == ERROR_NOT_ENOUGH_MEMORY, "case %u: status %u", Case, Status);
        HOST_CHECK_MSG(Read == 0 && Buffer == NULL && Resume == 0, "case %u: something was returned", Case);
        HOST_CHECK_MSG(Total == Count, "case %u: %u groups instead of %u", Case, Total, Count);
    }
    return HOST_CHECK_DONE();
}
