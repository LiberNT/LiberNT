/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The stack security cookie of a module
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

#ifdef _WIN64
#define LDRP_DEFAULT_COOKIE 0x00002B992DDFA232ULL
#define LDRP_COOKIE_MASK    0x0000FFFFFFFFFFFFULL
#else
#define LDRP_DEFAULT_COOKIE 0xBB40E64EUL
#define LDRP_SHORT_COOKIE   0xBB40UL
#endif

static
PULONG_PTR
LdrpFindSecurityCookie(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY Config;
    ULONG_PTR Base = (ULONG_PTR)LdrEntry->DllBase, Cookie;
    ULONG Size;

    Config = RtlImageDirectoryEntryToData(LdrEntry->DllBase, TRUE, IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG, &Size);
    if (Config == NULL || !LdrpIsRangeInImage(LdrEntry, (ULONG_PTR)Config, sizeof(Config->Size)) ||
        Config->Size < RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY, SEHandlerCount) ||
        !LdrpIsRangeInImage(LdrEntry, (ULONG_PTR)Config, Config->Size))
    {
        return NULL;
    }
    if (Config->Size >= RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY, GuardFlags) &&
        (Config->GuardFlags & IMAGE_GUARD_SECURITY_COOKIE_UNUSED))
    {
        return NULL;
    }

    Cookie = (ULONG_PTR)Config->SecurityCookie;
    if (Cookie <= Base || LdrEntry->SizeOfImage < sizeof(Cookie) || Cookie - Base >= LdrEntry->SizeOfImage - sizeof(Cookie))
        return NULL;
    return (PULONG_PTR)Cookie;
}

static
ULONG_PTR
LdrpGenerateSecurityCookie(
    _In_ PULONG_PTR Address)
{
    LARGE_INTEGER Counter;
    ULONG_PTR Cookie;

    NtQueryPerformanceCounter(&Counter, NULL);
    Cookie = Counter.LowPart ^ (ULONG_PTR)Address ^ (ULONG_PTR)NtCurrentTeb()->ClientId.UniqueProcess;
    Cookie ^= (ULONG_PTR)NtCurrentTeb()->ClientId.UniqueThread ^ SharedUserData->SystemTime.LowPart;
    Cookie ^= SharedUserData->SystemTime.High1Time ^ SharedUserData->TickCount.LowPart;
#ifdef _WIN64
    Cookie = (Cookie ^ ((ULONG_PTR)Counter.LowPart << 32) ^ ((ULONG_PTR)SharedUserData->TickCount.LowPart << 24)) & LDRP_COOKIE_MASK;
    return Cookie == 0 || Cookie == LDRP_DEFAULT_COOKIE ? LDRP_DEFAULT_COOKIE + 1 : Cookie;
#else
    if (*Address == LDRP_SHORT_COOKIE)
        Cookie = (USHORT)Cookie;
    if (Cookie == LDRP_DEFAULT_COOKIE)
        return LDRP_DEFAULT_COOKIE + 1;
    return Cookie == 0 || Cookie == LDRP_SHORT_COOKIE ? LDRP_SHORT_COOKIE + 1 : Cookie;
#endif
}

/* A cookie the image chose itself is left alone */
VOID
LdrpInitSecurityCookie(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_NT_HEADERS NtHeaders = RtlImageNtHeader(LdrEntry->DllBase);
    PIMAGE_SECTION_HEADER Section;
    PULONG_PTR Cookie;
    PVOID Page;
    SIZE_T Size = sizeof(*Cookie);
    ULONG Protection;

    if (NtHeaders == NULL || NtHeaders->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC)
        return;
    Cookie = LdrpFindSecurityCookie(LdrEntry);
    if (Cookie == NULL)
        return;
#ifdef _WIN64
    if (*Cookie != LDRP_DEFAULT_COOKIE)
        return;
#else
    if (*Cookie != LDRP_DEFAULT_COOKIE && *Cookie != LDRP_SHORT_COOKIE)
        return;
#endif

    Section = RtlImageRvaToSection(NtHeaders, LdrEntry->DllBase, (ULONG)((ULONG_PTR)Cookie - (ULONG_PTR)LdrEntry->DllBase));
    if (Section != NULL && (Section->Characteristics & IMAGE_SCN_MEM_WRITE))
    {
        *Cookie = LdrpGenerateSecurityCookie(Cookie);
        return;
    }

    Page = Cookie;
    if (!NT_SUCCESS(NtProtectVirtualMemory(NtCurrentProcess(), &Page, &Size, PAGE_READWRITE, &Protection)))
        return;
    *Cookie = LdrpGenerateSecurityCookie(Cookie);
    NtProtectVirtualMemory(NtCurrentProcess(), &Page, &Size, Protection, &Protection);
}
