/*
 * PE file resources: search in a module, its MUI file and its language-neutral file
 *
 * Copyright 1995 Thomas Sandford
 * Copyright 1996 Martin von Loewis
 * Copyright 2003 Alexandre Julliard
 * Copyright 1993 Robert J. Amstadt
 * Copyright 1997 Marcus Meissner
 * Copyright 2026 LiberNT
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include <ntdll.h>
#include <winnls.h>
#define NDEBUG
#include <debug.h>

static ULONG push_thread_ui_languages( USHORT *list, ULONG pos )
{
    WCHAR languages[5 * 5 + 1];
    ULONG count, size = RTL_NUMBER_OF(languages);
    PCWSTR current;

    if (!NT_SUCCESS(RtlGetThreadPreferredUILanguages( MUI_THREAD_LANGUAGES | MUI_LANGUAGE_ID, &count, languages, &size )))
        return pos;

    for (current = languages; *current; current += wcslen( current ) + 1)
    {
        UNICODE_STRING string;
        ULONG value;

        RtlInitUnicodeString( &string, current );
        if (!NT_SUCCESS(RtlUnicodeStringToInteger( &string, 16, &value ))) continue;
        pos = RtlpAddResourceLanguage( list, pos, (WORD)value );
        pos = RtlpAddResourceLanguage( list, pos, MAKELANGID( PRIMARYLANGID(value), SUBLANG_NEUTRAL ) );
    }
    return pos;
}

ULONG RtlpAddDefaultResourceLanguages( USHORT *list, ULONG pos, USHORT language )
{
    LANGID ui_language;

    /* user defaults, unless SYS_DEFAULT sublanguage specified  */
    if (SUBLANGID(language) != SUBLANG_SYS_DEFAULT)
    {
        pos = push_thread_ui_languages( list, pos );

        if (NT_SUCCESS(NtQueryDefaultUILanguage( &ui_language )))
        {
            pos = RtlpAddResourceLanguage( list, pos, ui_language );
            pos = RtlpAddResourceLanguage( list, pos, MAKELANGID( PRIMARYLANGID(ui_language), SUBLANG_NEUTRAL ) );
        }
    }

    /* now system defaults */
    if (NT_SUCCESS(NtQueryInstallUILanguage( &ui_language )))
    {
        pos = RtlpAddResourceLanguage( list, pos, ui_language );
        pos = RtlpAddResourceLanguage( list, pos, MAKELANGID( PRIMARYLANGID(ui_language), SUBLANG_NEUTRAL ) );
    }

    return RtlpAddResourceLanguage( list, pos, MAKELANGID( LANG_ENGLISH, SUBLANG_DEFAULT ) );
}

static BOOLEAN LdrpIsResourceNotFound( NTSTATUS Status )
{
    return Status == STATUS_RESOURCE_TYPE_NOT_FOUND ||
           Status == STATUS_RESOURCE_NAME_NOT_FOUND ||
           Status == STATUS_RESOURCE_LANG_NOT_FOUND;
}

static INT LdrpResourceNotFoundRank( NTSTATUS Status )
{
    switch (Status)
    {
        case STATUS_RESOURCE_LANG_NOT_FOUND: return 3;
        case STATUS_RESOURCE_NAME_NOT_FOUND: return 2;
        case STATUS_RESOURCE_TYPE_NOT_FOUND: return 1;
        case STATUS_RESOURCE_DATA_NOT_FOUND: return 0;
        default: return -1;
    }
}

static NTSTATUS LdrpPickResourceStatus( NTSTATUS Primary, NTSTATUS Secondary )
{
    if (NT_SUCCESS(Primary) ||
        (!LdrpIsResourceNotFound(Primary) && Primary != STATUS_RESOURCE_DATA_NOT_FOUND))
    {
        return Primary;
    }
    if (NT_SUCCESS(Secondary))
        return Secondary;
    if (LdrpResourceNotFoundRank(Secondary) > LdrpResourceNotFoundRank(Primary))
        return Secondary;
    return Primary;
}

static BOOLEAN LdrpIsNeutralFirstResourceType( ULONG_PTR Type )
{
    if (IS_INTRESOURCE(Type))
        return Type == (ULONG_PTR)RT_VERSION;
    return !_wcsicmp( (LPCWSTR)Type, L"MUI" );
}

static NTSTATUS LdrpFindLocalizedResourceEntry( PVOID BaseAddress, LDR_RESOURCE_INFO *info,
                                                ULONG level, void **ret, BOOLEAN want_dir,
     ULONG *language )
{
    NTSTATUS Status, MuiStatus;
    NTSTATUS MuiResStatus = STATUS_RESOURCE_DATA_NOT_FOUND;
    PVOID ResourceBase;
    USHORT Language = level > 2 ? (USHORT)info->Language : 0;

    if (want_dir || !level)
        return LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, want_dir, language );

    if (LdrpIsNeutralFirstResourceType( info->Type ))
    {
        Status = LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE, language );
        if (!LdrpIsResourceNotFound( Status ))
            return Status;

        MuiStatus = LdrpGetAlternateResourceModule( BaseAddress, info->Type, Language, &ResourceBase );
        if (MuiStatus == STATUS_RESOURCE_DATA_NOT_FOUND)
            return Status;
        if (!NT_SUCCESS(MuiStatus))
            return MuiStatus;

        return LdrpPickResourceStatus( LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, FALSE, language ),
                                       Status );
    }

    MuiStatus = LdrpGetAlternateResourceModule( BaseAddress, info->Type, Language, &ResourceBase );
    if (MuiStatus == STATUS_RESOURCE_DATA_NOT_FOUND)
        return LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE, language );

    if (NT_SUCCESS(MuiStatus))
    {
        MuiResStatus = LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, FALSE, language );
        if (!LdrpIsResourceNotFound( MuiResStatus ) && MuiResStatus != STATUS_RESOURCE_DATA_NOT_FOUND)
            return MuiResStatus;
    }

    Status = LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE, language );
    if (NT_SUCCESS(MuiStatus))
        return LdrpPickResourceStatus( Status, MuiResStatus );
    if (!LdrpIsResourceNotFound( Status ))
        return Status;
    return MuiStatus;
}

static BOOLEAN LdrpIsNeutralResourceType( ULONG_PTR Type )
{
    if (IS_INTRESOURCE(Type))
    {
        return Type == (ULONG_PTR)RT_CURSOR || Type == (ULONG_PTR)RT_BITMAP ||
               Type == (ULONG_PTR)RT_ICON || Type == (ULONG_PTR)RT_GROUP_CURSOR ||
               Type == (ULONG_PTR)RT_GROUP_ICON || Type == (ULONG_PTR)RT_ANICURSOR ||
               Type == (ULONG_PTR)RT_ANIICON;
    }
    return !_wcsicmp( (LPCWSTR)Type, L"AVI" );
}

NTSTATUS RtlpFindResourceEntry( PVOID BaseAddress, LDR_RESOURCE_INFO *info,
                     ULONG level, void **ret, BOOLEAN want_dir,
     ULONG *language )
{
    NTSTATUS Status, NeutralStatus;
    PVOID ResourceBase;

    Status = LdrpFindLocalizedResourceEntry( BaseAddress, info, level, ret, want_dir, language );
    if (!level || !LdrpIsNeutralResourceType( info->Type ) ||
        (!LdrpIsResourceNotFound( Status ) && Status != STATUS_RESOURCE_DATA_NOT_FOUND) ||
        !NT_SUCCESS(LdrpGetNeutralResourceModule( BaseAddress, &ResourceBase )))
    {
        return Status;
    }

    NeutralStatus = LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, want_dir, language );
    return LdrpPickResourceStatus( NeutralStatus, Status );
}

PVOID
NTAPI
RtlpGetResourceModuleForEntry(
    _In_ PVOID BaseAddress,
    _In_ PVOID Entry)
{
    return LdrpGetResourceModuleForEntry(BaseAddress, Entry);
}
