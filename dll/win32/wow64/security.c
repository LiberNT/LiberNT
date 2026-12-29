/*
 * WoW64 security functions
 *
 * Copyright 2021 Alexandre Julliard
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
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnt.h"
#include "winternl.h"
#include "wow64_private.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wow);


static TOKEN_GROUPS *token_groups_32to64( const TOKEN_GROUPS32 *groups32 )
{
    TOKEN_GROUPS *groups;
    ULONG i;

    if (!groups32) return NULL;
    groups = Wow64AllocateTemp( offsetof( TOKEN_GROUPS, Groups[groups32->GroupCount] ));
    groups->GroupCount = groups32->GroupCount;
    for (i = 0; i < groups->GroupCount; i++)
    {
        groups->Groups[i].Sid = ULongToPtr( groups32->Groups[i].Sid );
        groups->Groups[i].Attributes = groups32->Groups[i].Attributes;
    }
    return groups;
}

static inline OBJECT_TYPE_LIST *objtypelist_32to64( OBJECT_TYPE_LIST *list, const OBJECT_TYPE_LIST32 *list32 )
{
    if (!list32) return NULL;
    list->Level      = list32->Level;
    list->Sbz        = list32->Sbz;
    list->ObjectType = ULongToPtr( list32->ObjectType );
    return list;
}


/**********************************************************************
 *           wow64_NtAccessCheck
 */
NTSTATUS WINAPI wow64_NtAccessCheck( UINT *args )
{
    SECURITY_DESCRIPTOR *sd32 = get_ptr( &args );
    HANDLE handle = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    GENERIC_MAPPING *mapping = get_ptr( &args );
    PRIVILEGE_SET *privs = get_ptr( &args );
    ULONG *retlen = get_ptr( &args );
    ACCESS_MASK *access_granted = get_ptr( &args );
    NTSTATUS *access_status = get_ptr( &args );

    SECURITY_DESCRIPTOR sd;

    return NtAccessCheck( secdesc_32to64( &sd, sd32 ), handle, access, mapping, privs, retlen, access_granted, access_status );
}


/**********************************************************************
 *           wow64_NtAccessCheckAndAuditAlarm
 */
NTSTATUS WINAPI wow64_NtAccessCheckAndAuditAlarm( UINT *args )
{
    UNICODE_STRING32 *subsystem32 = get_ptr( &args );
    HANDLE handle = get_handle( &args );
    UNICODE_STRING32 *typename32 = get_ptr( &args );
    UNICODE_STRING32 *objname32 = get_ptr( &args );
    SECURITY_DESCRIPTOR *sd32 = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    GENERIC_MAPPING *mapping = get_ptr( &args );
    BOOLEAN creation = get_ulong( &args );
    ACCESS_MASK *access_granted = get_ptr( &args );
    NTSTATUS *access_status = get_ptr( &args );
    BOOLEAN *onclose = get_ptr( &args );

    UNICODE_STRING subsystem, typename, objname;
    SECURITY_DESCRIPTOR sd;

    return NtAccessCheckAndAuditAlarm( unicode_str_32to64( &subsystem, subsystem32 ), handle, unicode_str_32to64( &typename, typename32 ), unicode_str_32to64( &objname, objname32 ), secdesc_32to64( &sd, sd32 ), access, mapping, creation, access_granted, access_status, onclose );
}


/**********************************************************************
 *           wow64_NtAccessCheckByTypeAndAuditAlarm
 */
NTSTATUS WINAPI wow64_NtAccessCheckByTypeAndAuditAlarm( UINT *args )
{
    UNICODE_STRING32 *subsystem32 = get_ptr( &args );
    HANDLE handle = get_handle( &args );
    UNICODE_STRING32 *typename32 = get_ptr( &args );
    UNICODE_STRING32 *objname32 = get_ptr( &args );
    SECURITY_DESCRIPTOR *sd32 = get_ptr( &args );
    SID *sid = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    AUDIT_EVENT_TYPE audit_type = get_ulong( &args );
    ULONG flags = get_ulong( &args );
    OBJECT_TYPE_LIST32 *list32 = get_ptr( &args );
    ULONG list_len = get_ulong( &args );
    GENERIC_MAPPING *mapping = get_ptr( &args );
    BOOLEAN creation = get_ulong( &args );
    ACCESS_MASK *access_granted = get_ptr( &args );
    NTSTATUS *access_status = get_ptr( &args );
    BOOLEAN *onclose = get_ptr( &args );

    UNICODE_STRING subsystem, typename, objname;
    SECURITY_DESCRIPTOR sd;
    OBJECT_TYPE_LIST obj_list;

    return NtAccessCheckByTypeAndAuditAlarm( unicode_str_32to64( &subsystem, subsystem32 ), handle, unicode_str_32to64( &typename, typename32 ), unicode_str_32to64( &objname, objname32 ), secdesc_32to64( &sd, sd32 ), sid, access, audit_type, flags, objtypelist_32to64( &obj_list, list32 ), list_len, mapping, creation, access_granted, access_status, onclose );
}


/**********************************************************************
 *           wow64_NtAdjustGroupsToken
 */
NTSTATUS WINAPI wow64_NtAdjustGroupsToken( UINT *args )
{
    HANDLE handle = get_handle( &args );
    BOOLEAN reset = get_ulong( &args );
    TOKEN_GROUPS32 *groups = get_ptr( &args );
    ULONG len = get_ulong( &args );
    TOKEN_GROUPS32 *prev = get_ptr( &args );
    ULONG *retlen = get_ptr( &args );

#ifdef __LIBERNT__
    TOKEN_GROUPS *prev64;
    ULONG i, size, ret_size = 0, count_off, sid_off;
    NTSTATUS status;

    if (!prev || !len)
        return NtAdjustGroupsToken( handle, reset, token_groups_32to64( groups ), len, NULL, retlen );

    size = len * 2 + sizeof(TOKEN_GROUPS);
    prev64 = Wow64AllocateTemp( size );
    status = NtAdjustGroupsToken( handle, reset, token_groups_32to64( groups ), size, prev64, &ret_size );
    if (status == STATUS_SUCCESS || status == STATUS_NOT_ALL_ASSIGNED)
    {
        count_off = offsetof( TOKEN_GROUPS, Groups[prev64->GroupCount] );
        sid_off = offsetof( TOKEN_GROUPS32, Groups[prev64->GroupCount] );
        ret_size = ret_size - count_off + sid_off;
        if (len < ret_size)
        {
            if (retlen) *retlen = ret_size;
            return STATUS_BUFFER_TOO_SMALL;
        }
        prev->GroupCount = prev64->GroupCount;
        for (i = 0; i < prev64->GroupCount; i++)
        {
            prev->Groups[i].Sid = PtrToUlong( prev ) + sid_off + (ULONG)((char *)prev64->Groups[i].Sid - ((char *)prev64 + count_off));
            prev->Groups[i].Attributes = prev64->Groups[i].Attributes;
        }
        memcpy( (char *)prev + sid_off, (char *)prev64 + count_off, ret_size - sid_off );
    }
    if (retlen) *retlen = ret_size;
    return status;
#else
    FIXME( "%p %d %p %lu %p %p\n", handle, reset, groups, len, prev, retlen );
    return STATUS_NOT_IMPLEMENTED;
#endif
}


/**********************************************************************
 *           wow64_NtAdjustPrivilegesToken
 */
NTSTATUS WINAPI wow64_NtAdjustPrivilegesToken( UINT *args )
{
    HANDLE handle = get_handle( &args );
    BOOLEAN disable = get_ulong( &args );
    TOKEN_PRIVILEGES *privs = get_ptr( &args );
    ULONG len = get_ulong( &args );
    TOKEN_PRIVILEGES *prev = get_ptr( &args );
    ULONG *retlen = get_ptr( &args );

    return NtAdjustPrivilegesToken( handle, disable, privs, len, prev, retlen );
}


/**********************************************************************
 *           wow64_NtCloseObjectAuditAlarm
 */
NTSTATUS WINAPI wow64_NtCloseObjectAuditAlarm( UINT *args )
{
    UNICODE_STRING32 *subsystem32 = get_ptr( &args );
    HANDLE handle = get_handle( &args );
    BOOLEAN onclose = get_ulong( &args );

    UNICODE_STRING subsystem;

    return NtCloseObjectAuditAlarm( unicode_str_32to64( &subsystem, subsystem32 ), handle, onclose );
}


/**********************************************************************
 *           wow64_NtCreateLowBoxToken
 */
NTSTATUS WINAPI wow64_NtCreateLowBoxToken( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    HANDLE token = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    SID *sid = get_ptr( &args );
    ULONG count = get_ulong( &args );
    SID_AND_ATTRIBUTES32 *capabilities32 = get_ptr( &args );
    ULONG handle_count = get_ulong( &args );
    ULONG *handles32 = get_ptr( &args );

    struct object_attr64 attr;
    SID_AND_ATTRIBUTES *capabilities = NULL;
    HANDLE *handles = NULL, handle = 0;
    NTSTATUS status;
    ULONG i;

    *handle_ptr = 0;
    if (count && capabilities32)
    {
        capabilities = Wow64AllocateTemp( (SIZE_T)count * sizeof(*capabilities) );
        for (i = 0; i < count; i++)
        {
            capabilities[i].Sid = ULongToPtr( capabilities32[i].Sid );
            capabilities[i].Attributes = capabilities32[i].Attributes;
            /* Windows 11 reads the SIDs here, so one that cannot be read fails before the token is looked at */
            RtlLengthSid( capabilities[i].Sid );
        }
    }
    if (handle_count && handles32)
    {
        handles = Wow64AllocateTemp( (SIZE_T)handle_count * sizeof(*handles) );
        for (i = 0; i < handle_count; i++) handles[i] = LongToHandle( handles32[i] );
    }

    status = NtCreateLowBoxToken( &handle, token, access, objattr_32to64( &attr, attr32 ), sid, count, capabilities, handle_count, handles );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtCreateToken
 */
NTSTATUS WINAPI wow64_NtCreateToken( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    TOKEN_TYPE type = get_ulong( &args );
    LUID *luid = get_ptr( &args );
    LARGE_INTEGER *expire = get_ptr( &args );
    TOKEN_USER32 *user32 = get_ptr( &args );
    TOKEN_GROUPS32 *groups32 = get_ptr( &args );
    TOKEN_PRIVILEGES *privs = get_ptr( &args );
    TOKEN_OWNER32 *owner32 = get_ptr( &args );
    TOKEN_PRIMARY_GROUP32 *group32 = get_ptr( &args );
    TOKEN_DEFAULT_DACL32 *dacl32 = get_ptr( &args );
    TOKEN_SOURCE *source = get_ptr( &args );

    struct object_attr64 attr;
    TOKEN_USER user;
    TOKEN_OWNER owner;
    TOKEN_PRIMARY_GROUP group;
    TOKEN_DEFAULT_DACL dacl;
    HANDLE handle = 0;
    NTSTATUS status;

    status = NtCreateToken( &handle, access, objattr_32to64( &attr, attr32 ), type, luid, expire, token_user_32to64( &user, user32 ), token_groups_32to64( groups32 ), privs, token_owner_32to64( &owner, owner32 ), token_primary_group_32to64( &group, group32 ), token_default_dacl_32to64( &dacl, dacl32 ), source );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtDuplicateToken
 */
NTSTATUS WINAPI wow64_NtDuplicateToken( UINT *args )
{
    HANDLE token = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    BOOLEAN effective_only = get_ulong( &args );
    TOKEN_TYPE type = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    struct object_attr64 attr;
    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtDuplicateToken( token, access, objattr_32to64( &attr, attr32 ), effective_only, type, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtFilterToken
 */
NTSTATUS WINAPI wow64_NtFilterToken( UINT *args )
{
    HANDLE token = get_handle( &args );
    ULONG flags = get_ulong( &args );
    TOKEN_GROUPS32 *disable_sids32 = get_ptr( &args );
    TOKEN_PRIVILEGES *privs = get_ptr( &args );
    TOKEN_GROUPS32 *restrict_sids32 = get_ptr( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtFilterToken( token, flags, token_groups_32to64( disable_sids32 ), privs, token_groups_32to64( restrict_sids32 ), &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtCompareTokens
 */
NTSTATUS WINAPI wow64_NtCompareTokens( UINT *args )
{
    HANDLE first = get_handle( &args );
    HANDLE second = get_handle( &args );
    BOOLEAN *equal = get_ptr( &args );

    return NtCompareTokens( first, second, equal );
}

/**********************************************************************
 *           wow64_NtImpersonateAnonymousToken
 */
NTSTATUS WINAPI wow64_NtImpersonateAnonymousToken( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtImpersonateAnonymousToken( handle );
}


/**********************************************************************
 *           wow64_NtOpenProcessToken
 */
NTSTATUS WINAPI wow64_NtOpenProcessToken( UINT *args )
{
    HANDLE process = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenProcessToken( process, access, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtOpenProcessTokenEx
 */
NTSTATUS WINAPI wow64_NtOpenProcessTokenEx( UINT *args )
{
    HANDLE process = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG attributes = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenProcessTokenEx( process, access, attributes, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtOpenThreadToken
 */
NTSTATUS WINAPI wow64_NtOpenThreadToken( UINT *args )
{
    HANDLE thread = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    BOOLEAN self = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenThreadToken( thread, access, self, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtOpenThreadTokenEx
 */
NTSTATUS WINAPI wow64_NtOpenThreadTokenEx( UINT *args )
{
    HANDLE thread = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    BOOLEAN self = get_ulong( &args );
    ULONG attributes = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenThreadTokenEx( thread, access, self, attributes, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtPrivilegeCheck
 */
NTSTATUS WINAPI wow64_NtPrivilegeCheck( UINT *args )
{
    HANDLE token = get_handle( &args );
    PRIVILEGE_SET *privs = get_ptr( &args );
    BOOLEAN *res = get_ptr( &args );

    return NtPrivilegeCheck( token, privs, res );
}


#ifdef __LIBERNT__
typedef struct
{
    ULONG SidCount;
    ULONG SidLength;
    ULONG Sids;
    ULONG RestrictedSidCount;
    ULONG RestrictedSidLength;
    ULONG RestrictedSids;
    ULONG PrivilegeCount;
    ULONG PrivilegeLength;
    ULONG Privileges;
    LUID AuthenticationId;
} TOKEN_GROUPS_AND_PRIVILEGES32;

C_ASSERT( sizeof(TOKEN_GROUPS_AND_PRIVILEGES32) == 44 );

typedef struct
{
    ULONG SidCount;
    ULONG SidAttr;
    ULONG Hash[SID_HASH_SIZE];
} SID_AND_ATTRIBUTES_HASH32;

C_ASSERT( sizeof(SID_AND_ATTRIBUTES_HASH32) == 136 );

typedef struct
{
    ULONG SidHash;
    ULONG RestrictedSidHash;
    ULONG Privileges;
    LUID AuthenticationId;
    TOKEN_TYPE TokenType;
    SECURITY_IMPERSONATION_LEVEL ImpersonationLevel;
    TOKEN_MANDATORY_POLICY MandatoryPolicy;
    ULONG Flags;
    ULONG AppContainerNumber;
    ULONG PackageSid;
    ULONG CapabilitiesHash;
    ULONG TrustLevelSid;
    ULONG SecurityAttributes;
} TOKEN_ACCESS_INFORMATION32;

C_ASSERT( sizeof(TOKEN_ACCESS_INFORMATION32) == 56 );

static ULONG sid_and_attributes_length32( const SID_AND_ATTRIBUTES *attrs, ULONG count )
{
    ULONG i, size = count * sizeof(SID_AND_ATTRIBUTES32);

    for (i = 0; i < count; i++) size += (RtlLengthSid( attrs[i].Sid ) + 3) & ~3;
    return size;
}

static void put_sid_and_attributes32( SID_AND_ATTRIBUTES32 *attrs32, const SID_AND_ATTRIBUTES *attrs, ULONG count )
{
    char *sid32 = (char *)(attrs32 + count);
    ULONG i, sid_len;

    for (i = 0; i < count; i++)
    {
        sid_len = RtlLengthSid( attrs[i].Sid );
        memcpy( sid32, attrs[i].Sid, sid_len );
        attrs32[i].Sid = PtrToUlong( sid32 );
        attrs32[i].Attributes = attrs[i].Attributes;
        sid32 += (sid_len + 3) & ~3;
    }
}

static ULONG sid_hash_length32( const SID_AND_ATTRIBUTES_HASH *hash )
{
    return sizeof(SID_AND_ATTRIBUTES_HASH32) + sid_and_attributes_length32( hash->SidAttr, hash->SidCount );
}

static char *put_sid_hash32( char *ptr, const SID_AND_ATTRIBUTES_HASH *hash )
{
    SID_AND_ATTRIBUTES_HASH32 *hash32 = (SID_AND_ATTRIBUTES_HASH32 *)ptr;
    ULONG i;

    hash32->SidCount = hash->SidCount;
    hash32->SidAttr = PtrToUlong( hash32 + 1 );
    for (i = 0; i < SID_HASH_SIZE; i++) hash32->Hash[i] = (ULONG)hash->Hash[i];
    put_sid_and_attributes32( (SID_AND_ATTRIBUTES32 *)(hash32 + 1), hash->SidAttr, hash->SidCount );
    return ptr + sid_hash_length32( hash );
}

static char *put_sid32( char *ptr, SID *sid, ULONG *sid32 )
{
    ULONG sid_len = sid ? RtlLengthSid( sid ) : 0;

    *sid32 = sid ? PtrToUlong( ptr ) : 0;
    memcpy( ptr, sid, sid_len );
    return ptr + sid_len;
}

static NTSTATUS query_token_access_information32( HANDLE handle, TOKEN_ACCESS_INFORMATION32 *access32, ULONG len, ULONG *retlen )
{
    TOKEN_ACCESS_INFORMATION *access;
    ULONG size, privs_len;
    NTSTATUS status;
    char *ptr;

    status = NtQueryInformationToken( handle, TokenAccessInformation, NULL, 0, &size );
    if (status != STATUS_BUFFER_TOO_SMALL) return status;
    access = Wow64AllocateTemp( size );
    status = NtQueryInformationToken( handle, TokenAccessInformation, access, size, &size );
    if (status) return status;

    privs_len = offsetof( TOKEN_PRIVILEGES, Privileges[access->Privileges->PrivilegeCount] );
    size = sizeof(*access32) + sid_hash_length32( access->SidHash ) + sid_hash_length32( access->RestrictedSidHash ) +
           sid_hash_length32( access->CapabilitiesHash ) + privs_len;
    if (access->PackageSid) size += RtlLengthSid( access->PackageSid );
    if (access->TrustLevelSid) size += RtlLengthSid( access->TrustLevelSid );
    *retlen = size;
    if (len < size) return STATUS_BUFFER_TOO_SMALL;

    access32->AuthenticationId = access->AuthenticationId;
    access32->TokenType = access->TokenType;
    access32->ImpersonationLevel = access->ImpersonationLevel;
    access32->MandatoryPolicy = access->MandatoryPolicy;
    access32->Flags = access->Flags;
    access32->AppContainerNumber = access->AppContainerNumber;

    /* Windows 11 leaves SecurityAttributes as the caller had it */
    ptr = (char *)(access32 + 1);
    access32->SidHash = PtrToUlong( ptr );
    ptr = put_sid_hash32( ptr, access->SidHash );
    access32->RestrictedSidHash = PtrToUlong( ptr );
    ptr = put_sid_hash32( ptr, access->RestrictedSidHash );
    ptr = put_sid32( ptr, access->PackageSid, &access32->PackageSid );
    ptr = put_sid32( ptr, access->TrustLevelSid, &access32->TrustLevelSid );
    access32->CapabilitiesHash = PtrToUlong( ptr );
    ptr = put_sid_hash32( ptr, access->CapabilitiesHash );
    access32->Privileges = PtrToUlong( ptr );
    memcpy( ptr, access->Privileges, privs_len );
    return STATUS_SUCCESS;
}
#endif

/**********************************************************************
 *           wow64_NtQueryInformationToken
 */
NTSTATUS WINAPI wow64_NtQueryInformationToken( UINT *args )
{
    HANDLE handle = get_handle( &args );
    TOKEN_INFORMATION_CLASS class = get_ulong( &args );
    void *info = get_ptr( &args );
    ULONG len = get_ulong( &args );
    ULONG *retlen = get_ptr( &args );

    NTSTATUS status;
    ULONG ret_size, sid_len;

    switch (class)
    {
    case TokenPrivileges: /* TOKEN_PRIVILEGES */
    case TokenImpersonationLevel:  /* SECURITY_IMPERSONATION_LEVEL */
#ifndef __LIBERNT__
    case TokenStatistics:  /* TOKEN_STATISTICS */
#endif
    case TokenType: /* TOKEN_TYPE */
    case TokenElevationType:  /* TOKEN_ELEVATION_TYPE */
    case TokenElevation: /* TOKEN_ELEVATION */
    case TokenSessionId:  /* ULONG */
    case TokenVirtualizationEnabled:  /* ULONG */
    case TokenUIAccess:  /* ULONG */
    case TokenIsAppContainer:  /* ULONG */
#ifdef __LIBERNT__
    case TokenSource:  /* TOKEN_SOURCE */
    case TokenSandBoxInert:  /* ULONG */
    case TokenOrigin:  /* TOKEN_ORIGIN */
    case TokenAuditPolicy:  /* TOKEN_AUDIT_POLICY */
    case TokenHasRestrictions:  /* BOOLEAN */
    case TokenVirtualizationAllowed:  /* ULONG */
    case TokenMandatoryPolicy:  /* TOKEN_MANDATORY_POLICY */
    case TokenAppContainerNumber:  /* ULONG */
    case TokenPrivateNameSpace:  /* ULONG */
    case TokenIsSandboxed:  /* ULONG */
    case TokenIsAppSilo:  /* ULONG */
#endif
        /* nothing to map */
        return NtQueryInformationToken( handle, class, info, len, retlen );

#ifdef __LIBERNT__
    case TokenStatistics:  /* TOKEN_STATISTICS */
    {
        TOKEN_STATISTICS stats;

        status = NtQueryInformationToken( handle, class, &stats, sizeof(stats), &ret_size );
        if (status) return status;
        if (len >= sizeof(stats)) memcpy( info, &stats, sizeof(stats) );
        else status = STATUS_BUFFER_TOO_SMALL;
        if (retlen) *retlen = sizeof(stats);
        return status;
    }

    case TokenUserClaimAttributes:  /* CLAIM_SECURITY_ATTRIBUTES_INFORMATION */
    case TokenDeviceClaimAttributes:  /* CLAIM_SECURITY_ATTRIBUTES_INFORMATION */
    case TokenSingletonAttributes:  /* CLAIM_SECURITY_ATTRIBUTES_INFORMATION */
    {
        CLAIM_SECURITY_ATTRIBUTES_INFORMATION claims;

        /* TODO: convert the claims once the kernel keeps any; without them Windows 11 answers with the 64-bit header */
        if (!retlen) return STATUS_ACCESS_VIOLATION;
        status = NtQueryInformationToken( handle, class, &claims, sizeof(claims), &ret_size );
        if (status) return status;
        *retlen = sizeof(claims);
        if (len < sizeof(claims)) return STATUS_BUFFER_TOO_SMALL;
        memset( info, 0, len );
        memcpy( info, &claims, sizeof(claims) );
        return STATUS_SUCCESS;
    }

    case TokenAccessInformation:  /* TOKEN_ACCESS_INFORMATION */
        if (!retlen) return STATUS_ACCESS_VIOLATION;
        return query_token_access_information32( handle, info, len, retlen );

    case TokenGroupsAndPrivileges:  /* TOKEN_GROUPS_AND_PRIVILEGES */
    {
        TOKEN_GROUPS_AND_PRIVILEGES32 *gap32 = info;
        TOKEN_GROUPS_AND_PRIVILEGES *gap;
        ULONG sids_len, restricted_len;

        status = NtQueryInformationToken( handle, class, NULL, 0, &ret_size );
        if (status != STATUS_BUFFER_TOO_SMALL) return status;
        /* Windows 11 asks for the room of the 64-bit answer */
        if ((!info && len) || len < ret_size)
        {
            if (retlen) *retlen = ret_size;
            return !info && len ? STATUS_INVALID_PARAMETER : STATUS_BUFFER_TOO_SMALL;
        }
        gap = Wow64AllocateTemp( ret_size );
        status = NtQueryInformationToken( handle, class, gap, ret_size, &ret_size );
        if (status) return status;
        sids_len = sid_and_attributes_length32( gap->Sids, gap->SidCount );
        restricted_len = sid_and_attributes_length32( gap->RestrictedSids, gap->RestrictedSidCount );
        if (len >= sizeof(*gap32) + sids_len + restricted_len + gap->PrivilegeLength)
        {
            char *ptr = (char *)(gap32 + 1);

            gap32->SidCount = gap->SidCount;
            gap32->SidLength = sids_len;
            gap32->Sids = PtrToUlong( ptr );
            put_sid_and_attributes32( (SID_AND_ATTRIBUTES32 *)ptr, gap->Sids, gap->SidCount );
            ptr += sids_len;
            gap32->RestrictedSidCount = gap->RestrictedSidCount;
            gap32->RestrictedSidLength = restricted_len;
            gap32->RestrictedSids = gap->RestrictedSidCount ? PtrToUlong( ptr ) : 0;
            put_sid_and_attributes32( (SID_AND_ATTRIBUTES32 *)ptr, gap->RestrictedSids, gap->RestrictedSidCount );
            ptr += restricted_len;
            gap32->PrivilegeCount = gap->PrivilegeCount;
            gap32->PrivilegeLength = gap->PrivilegeLength;
            gap32->Privileges = PtrToUlong( ptr );
            memcpy( ptr, gap->Privileges, gap->PrivilegeLength );
            gap32->AuthenticationId = gap->AuthenticationId;
        }
        else return STATUS_BUFFER_TOO_SMALL;
        /* Windows 11 counts each privilege as one byte here */
        if (retlen) *retlen = sizeof(*gap32) + sids_len + restricted_len + gap->PrivilegeCount;
        return status;
    }
#endif

    case TokenUser:  /* TOKEN_USER + SID */
    case TokenIntegrityLevel:  /* TOKEN_MANDATORY_LABEL + SID */
    {
        ULONG_PTR buffer[(sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE + sizeof(ULONG_PTR) - 1) / sizeof(ULONG_PTR)];
        TOKEN_USER *user = (TOKEN_USER *)buffer;
        TOKEN_USER32 *user32 = info;
        SID *sid;

        status = NtQueryInformationToken( handle, class, &buffer, sizeof(buffer), &ret_size );
        if (status) return status;
        sid = user->User.Sid;
        sid_len = offsetof( SID, SubAuthority[sid->SubAuthorityCount] );
        if (len >= sizeof(*user32) + sid_len)
        {
            user32->User.Sid = PtrToUlong( user32 + 1 );
            user32->User.Attributes = user->User.Attributes;
            memcpy( user32 + 1, sid, sid_len );
        }
        else status = STATUS_BUFFER_TOO_SMALL;
        if (retlen) *retlen = sizeof(*user32) + sid_len;
        return status;
    }

    case TokenOwner:  /* TOKEN_OWNER + SID  */
    case TokenPrimaryGroup:  /* TOKEN_PRIMARY_GROUP + SID */
    case TokenAppContainerSid:  /* TOKEN_APPCONTAINER_INFORMATION + SID */
#ifdef __LIBERNT__
    case TokenProcessTrustLevel:  /* PSID + SID */
#endif
    {
        ULONG_PTR buffer[(sizeof(TOKEN_OWNER) + SECURITY_MAX_SID_SIZE + sizeof(ULONG_PTR) - 1) / sizeof(ULONG_PTR)];
        TOKEN_OWNER *owner = (TOKEN_OWNER *)buffer;
        TOKEN_OWNER32 *owner32 = info;
        SID *sid;

        status = NtQueryInformationToken( handle, class, &buffer, sizeof(buffer), &ret_size );
        if (status) return status;
        sid = owner->Owner;
        sid_len = sid ? offsetof( SID, SubAuthority[sid->SubAuthorityCount] ) : 0;
        if (len >= sizeof(*owner32) + sid_len)
        {
            owner32->Owner = sid ? PtrToUlong( owner32 + 1 ) : 0;
            if (sid_len) memcpy( owner32 + 1, sid, sid_len );
        }
        else status = STATUS_BUFFER_TOO_SMALL;
        if (retlen) *retlen = sizeof(*owner32) + sid_len;
        return status;
    }

    case TokenGroups:  /* TOKEN_GROUPS */
    case TokenLogonSid:   /* TOKEN_GROUPS */
#ifdef __LIBERNT__
    case TokenRestrictedSids:  /* TOKEN_GROUPS */
    case TokenCapabilities:  /* TOKEN_GROUPS */
    case TokenDeviceGroups:  /* TOKEN_GROUPS */
#endif
    {
        TOKEN_GROUPS32 *groups32 = info;
        TOKEN_GROUPS *groups;
        ULONG i, group_len, group32_len;

#ifdef __LIBERNT__
        if (!retlen) return STATUS_ACCESS_VIOLATION;
#endif
        status = NtQueryInformationToken( handle, class, NULL, 0, &ret_size );
        if (status != STATUS_BUFFER_TOO_SMALL) return status;
        groups = Wow64AllocateTemp( ret_size );
        status = NtQueryInformationToken( handle, class, groups, ret_size, &ret_size );
        if (status) return status;
        group_len = offsetof( TOKEN_GROUPS, Groups[groups->GroupCount] );
        group32_len = offsetof( TOKEN_GROUPS32, Groups[groups->GroupCount] );
        sid_len = groups->GroupCount ? ret_size - group_len : 0;
        ret_size = group32_len + sid_len;
        if (retlen) *retlen = ret_size;
        if (len >= ret_size)
        {
            SID *sid = (SID *)((char *)groups + group_len);
            SID *sid32 = (SID *)((char *)groups32 + group32_len);

            memcpy( sid32, sid, sid_len );
            groups32->GroupCount = groups->GroupCount;
            for (i = 0; i < groups->GroupCount; i++)
            {
                groups32->Groups[i].Sid = PtrToUlong(sid32) + ((char *)groups->Groups[i].Sid - (char *)sid);
                groups32->Groups[i].Attributes = groups->Groups[i].Attributes;
            }
        }
        else status = STATUS_BUFFER_TOO_SMALL;
        return status;
    }

    case TokenDefaultDacl:  /* TOKEN_DEFAULT_DACL + ACL */
    {
        ULONG size = len + sizeof(TOKEN_DEFAULT_DACL) - sizeof(TOKEN_DEFAULT_DACL32);
        TOKEN_DEFAULT_DACL32 *dacl32 = info;
        TOKEN_DEFAULT_DACL *dacl = Wow64AllocateTemp( size );

        ret_size = 0;
        status = NtQueryInformationToken( handle, class, dacl, size, &ret_size );
        if (status && !ret_size) return status;
        if (!status)
        {
            dacl32->DefaultDacl = dacl->DefaultDacl ? PtrToUlong( dacl32 + 1 ) : 0;
            if (dacl->DefaultDacl) memcpy( dacl32 + 1, dacl->DefaultDacl, ret_size - sizeof(*dacl) );
        }
        if (retlen) *retlen = ret_size + sizeof(*dacl32) - sizeof(*dacl);
        return status;
    }

    case TokenLinkedToken:  /* TOKEN_LINKED_TOKEN */
    {
        TOKEN_LINKED_TOKEN link;

#ifdef __LIBERNT__
        if (len != sizeof(ULONG)) status = NtQueryInformationToken( handle, class, NULL, 0, &ret_size );
        else
#endif
        status = NtQueryInformationToken( handle, class, &link, sizeof(link), &ret_size );
        if (!status) *(ULONG *)info = HandleToLong( link.LinkedToken );
        if (retlen) *retlen = sizeof(ULONG);
        return status;
    }

#ifdef __LIBERNT__
    case TokenBnoIsolation:
    {
        TOKEN_BNO_ISOLATION_INFORMATION32 *bno32 = info;
        TOKEN_BNO_ISOLATION_INFORMATION *bno;
        ULONG str_len;

        if (!retlen) return STATUS_ACCESS_VIOLATION;
        status = NtQueryInformationToken( handle, class, NULL, 0, &ret_size );
        if (status != STATUS_BUFFER_TOO_SMALL) return status;
        bno = Wow64AllocateTemp( ret_size );
        status = NtQueryInformationToken( handle, class, bno, ret_size, &ret_size );
        if (status) return status;
        str_len = ret_size - sizeof(*bno);
        ret_size = sizeof(*bno32) + str_len;
        if (len >= ret_size)
        {
            bno32->IsolationPrefix = bno->IsolationPrefix ? PtrToUlong( bno32 + 1 ) : 0;
            bno32->IsolationEnabled = bno->IsolationEnabled;
            if (bno->IsolationPrefix) memcpy( bno32 + 1, bno->IsolationPrefix, str_len );
        }
        else status = STATUS_BUFFER_TOO_SMALL;
        if (retlen) *retlen = ret_size;
        return status;
    }

    case TokenSecurityAttributes:
        status = query_token_security_attributes32( handle, NULL, 0, info, len, retlen );
        if (!status) memset( (char *)info + *retlen, 0, len - *retlen );
        return status;
#endif

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtQueryInformationToken: unsupported class %u\n", class );
#else
        FIXME( "unsupported class %u\n", class );
#endif
        return STATUS_INVALID_INFO_CLASS;
    }
}


/**********************************************************************
 *           wow64_NtQuerySecurityObject
 */
NTSTATUS WINAPI wow64_NtQuerySecurityObject( UINT *args )
{
    HANDLE handle = get_handle( &args );
    SECURITY_INFORMATION info = get_ulong( &args );
    SECURITY_DESCRIPTOR *sd = get_ptr( &args );
    ULONG len = get_ulong( &args );
    ULONG *retlen = get_ptr( &args );

    /* returned descriptor is always SE_SELF_RELATIVE, no mapping needed */
    return NtQuerySecurityObject( handle, info, sd, len, retlen );
}


/**********************************************************************
 *           wow64_NtSetInformationToken
 */
NTSTATUS WINAPI wow64_NtSetInformationToken( UINT *args )
{
    HANDLE handle = get_handle( &args );
    TOKEN_INFORMATION_CLASS class = get_ulong( &args );
    void *ptr = get_ptr( &args );
    ULONG len = get_ulong( &args );

    switch (class)
    {
    case TokenIntegrityLevel: /* TOKEN_MANDATORY_LABEL */
        if (len >= sizeof(TOKEN_MANDATORY_LABEL32))
        {
            TOKEN_MANDATORY_LABEL32 *label32 = ptr;
            TOKEN_MANDATORY_LABEL label;

            label.Label.Sid = ULongToPtr( label32->Label.Sid );
            label.Label.Attributes = label32->Label.Attributes;
            return NtSetInformationToken( handle, class, &label, sizeof(label) );
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    case TokenSessionId:   /* ULONG */
#ifdef __LIBERNT__
    case TokenOrigin:  /* TOKEN_ORIGIN */
    case TokenVirtualizationAllowed:  /* ULONG */
    case TokenVirtualizationEnabled:  /* ULONG */
    case TokenUIAccess:  /* ULONG */
    case TokenMandatoryPolicy:  /* TOKEN_MANDATORY_POLICY */
    case TokenSessionReference:  /* ULONG */
    case TokenAuditPolicy:  /* TOKEN_AUDIT_POLICY */
    case TokenPrivateNameSpace:  /* ULONG */
    case TokenChildProcessFlags:  /* ULONG */
#endif
        return NtSetInformationToken( handle, class, ptr, len );

#ifdef __LIBERNT__
    case TokenOwner:  /* TOKEN_OWNER */
    case TokenPrimaryGroup:  /* TOKEN_PRIMARY_GROUP */
        if (len >= sizeof(ULONG))
        {
            PSID sid = ULongToPtr( *(ULONG *)ptr );

            return NtSetInformationToken( handle, class, &sid, sizeof(sid) );
        }
        return STATUS_INFO_LENGTH_MISMATCH;

    case TokenLinkedToken:  /* TOKEN_LINKED_TOKEN */
        if (len >= sizeof(ULONG))
        {
            TOKEN_LINKED_TOKEN link = { LongToHandle( *(LONG *)ptr ) };

            return NtSetInformationToken( handle, class, &link, sizeof(link) );
        }
        return STATUS_INFO_LENGTH_MISMATCH;

    case TokenSecurityAttributes:
        return set_token_security_attributes32( handle, ptr, len );
#endif

    case TokenDefaultDacl:   /* TOKEN_DEFAULT_DACL */
        if (len >= sizeof(TOKEN_DEFAULT_DACL32))
        {
            TOKEN_DEFAULT_DACL32 *dacl32 = ptr;
            TOKEN_DEFAULT_DACL dacl = { ULongToPtr( dacl32->DefaultDacl ) };

            return NtSetInformationToken( handle, class, &dacl, sizeof(dacl) );
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtSetInformationToken: unsupported class %u\n", class );
        return STATUS_INVALID_INFO_CLASS;
#else
        FIXME( "unsupported class %u\n", class );
        return STATUS_NOT_IMPLEMENTED;
#endif
    }
}


/**********************************************************************
 *           wow64_NtSetSecurityObject
 */
NTSTATUS WINAPI wow64_NtSetSecurityObject( UINT *args )
{
    HANDLE handle = get_handle( &args );
    SECURITY_INFORMATION info = get_ulong( &args );
    SECURITY_DESCRIPTOR *sd32 = get_ptr( &args );

    SECURITY_DESCRIPTOR sd;

    return NtSetSecurityObject( handle, info, secdesc_32to64( &sd, sd32 ));
}
