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

IMAGE_RESOURCE_DIRECTORY *find_entry_by_name( IMAGE_RESOURCE_DIRECTORY *dir, LPCWSTR name, void *root, int want_dir );
IMAGE_RESOURCE_DIRECTORY *find_entry_by_id( IMAGE_RESOURCE_DIRECTORY *dir, WORD id, void *root, int want_dir );
IMAGE_RESOURCE_DIRECTORY *find_first_entry( IMAGE_RESOURCE_DIRECTORY *dir, void *root, int want_dir );
int push_language( USHORT *list, ULONG pos, WORD lang );

static int push_thread_ui_languages( USHORT *list, int pos )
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
        pos = push_language( list, pos, (WORD)value );
        pos = push_language( list, pos, MAKELANGID( PRIMARYLANGID(value), SUBLANG_NEUTRAL ) );
    }
    return pos;
}

/**********************************************************************
 *  find_entry
 *
 * Find a resource entry
 */
NTSTATUS LdrpFindModuleResourceEntry( PVOID BaseAddress, LDR_RESOURCE_INFO *info,
                                      ULONG level, void **ret, BOOLEAN want_dir )
{
    ULONG size;
    void *root;
    IMAGE_RESOURCE_DIRECTORY *resdirptr;
    USHORT list[20];  /* list of languages to try */
    int i, pos = 0;
    LANGID ui_language;

    root = RtlImageDirectoryEntryToData( BaseAddress, TRUE, IMAGE_DIRECTORY_ENTRY_RESOURCE, &size );
    if (!root) return STATUS_RESOURCE_DATA_NOT_FOUND;
    if (size < sizeof(*resdirptr)) return STATUS_RESOURCE_DATA_NOT_FOUND;
    resdirptr = root;

    if (!level--) goto done;
    if (!(*ret = find_entry_by_name( resdirptr, (LPCWSTR)info->Type, root, want_dir || level )))
        return STATUS_RESOURCE_TYPE_NOT_FOUND;
    if (!level--) return STATUS_SUCCESS;

    resdirptr = *ret;
    if (!(*ret = find_entry_by_name( resdirptr, (LPCWSTR)info->Name, root, want_dir || level )))
        return STATUS_RESOURCE_NAME_NOT_FOUND;
    if (!level--) return STATUS_SUCCESS;
    if (level) return STATUS_INVALID_PARAMETER;  /* level > 3 */

    /* 1. specified language */
    pos = push_language( list, pos, info->Language );

    /* 2. specified language with neutral sublanguage */
    pos = push_language( list, pos, MAKELANGID( PRIMARYLANGID(info->Language), SUBLANG_NEUTRAL ) );

    /* 3. neutral language with neutral sublanguage */
    pos = push_language( list, pos, MAKELANGID( LANG_NEUTRAL, SUBLANG_NEUTRAL ) );

    /* if no explicitly specified language, try some defaults */
    if (PRIMARYLANGID(info->Language) == LANG_NEUTRAL)
    {
        /* user defaults, unless SYS_DEFAULT sublanguage specified  */
        if (SUBLANGID(info->Language) != SUBLANG_SYS_DEFAULT)
        {
            /* 4. thread UI languages */
            pos = push_thread_ui_languages( list, pos );

            if (NT_SUCCESS(NtQueryDefaultUILanguage(&ui_language)))
            {
                /* 5. user UI language */
                pos = push_language( list, pos, ui_language );

                /* 6. user UI language with neutral sublanguage  */
                pos = push_language( list, pos, MAKELANGID( PRIMARYLANGID(ui_language), SUBLANG_NEUTRAL ) );
            }
        }

        /* now system defaults */

        if (NT_SUCCESS(NtQueryInstallUILanguage(&ui_language)))
        {
            /* 7. system UI language */
            pos = push_language( list, pos, ui_language );

            /* 8. system UI language with neutral sublanguage */
            pos = push_language( list, pos, MAKELANGID( PRIMARYLANGID(ui_language), SUBLANG_NEUTRAL ) );
        }

        /* 9. English */
        pos = push_language( list, pos, MAKELANGID( LANG_ENGLISH, SUBLANG_DEFAULT ) );
    }

    resdirptr = *ret;
    for (i = 0; i < pos; i++)
        if ((*ret = find_entry_by_id( resdirptr, list[i], root, want_dir ))) return STATUS_SUCCESS;

    /* if no explicitly specified language, return the first entry */
    if (PRIMARYLANGID(info->Language) == LANG_NEUTRAL)
    {
        if ((*ret = find_first_entry( resdirptr, root, want_dir ))) return STATUS_SUCCESS;
    }
    return STATUS_RESOURCE_LANG_NOT_FOUND;

done:
    *ret = resdirptr;
    return STATUS_SUCCESS;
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
                                                ULONG level, void **ret, int want_dir )
{
    NTSTATUS Status, MuiStatus;
    NTSTATUS MuiResStatus = STATUS_RESOURCE_DATA_NOT_FOUND;
    PVOID ResourceBase;
    USHORT Language = level > 2 ? (USHORT)info->Language : 0;

    if (want_dir || !level)
        return LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, !!want_dir );

    if (LdrpIsNeutralFirstResourceType( info->Type ))
    {
        Status = LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE );
        if (!LdrpIsResourceNotFound( Status ))
            return Status;

        MuiStatus = LdrpGetAlternateResourceModule( BaseAddress, info->Type, Language, &ResourceBase );
        if (MuiStatus == STATUS_RESOURCE_DATA_NOT_FOUND)
            return Status;
        if (!NT_SUCCESS(MuiStatus))
            return MuiStatus;

        return LdrpPickResourceStatus( LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, FALSE ),
                                       Status );
    }

    MuiStatus = LdrpGetAlternateResourceModule( BaseAddress, info->Type, Language, &ResourceBase );
    if (MuiStatus == STATUS_RESOURCE_DATA_NOT_FOUND)
        return LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE );

    if (NT_SUCCESS(MuiStatus))
    {
        MuiResStatus = LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, FALSE );
        if (!LdrpIsResourceNotFound( MuiResStatus ) && MuiResStatus != STATUS_RESOURCE_DATA_NOT_FOUND)
            return MuiResStatus;
    }

    Status = LdrpFindModuleResourceEntry( BaseAddress, info, level, ret, FALSE );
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

NTSTATUS find_entry( PVOID BaseAddress, LDR_RESOURCE_INFO *info,
                     ULONG level, void **ret, int want_dir )
{
    NTSTATUS Status, NeutralStatus;
    PVOID ResourceBase;

    Status = LdrpFindLocalizedResourceEntry( BaseAddress, info, level, ret, want_dir );
    if (!level || !LdrpIsNeutralResourceType( info->Type ) ||
        (!LdrpIsResourceNotFound( Status ) && Status != STATUS_RESOURCE_DATA_NOT_FOUND) ||
        !NT_SUCCESS(LdrpGetNeutralResourceModule( BaseAddress, &ResourceBase )))
    {
        return Status;
    }

    NeutralStatus = LdrpFindModuleResourceEntry( ResourceBase, info, level, ret, !!want_dir );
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
