/*
 * PROJECT:     LiberNT Security Host
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Event trace provider and session security descriptors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define _EVNT_SOURCE_
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "evntcons.h"
#include "wine/debug.h"

BOOLEAN NTAPI RtlValidRelativeSecurityDescriptor(PSECURITY_DESCRIPTOR, ULONG, SECURITY_INFORMATION);

WINE_DEFAULT_DEBUG_CHANNEL(eventlog);

static const GUID default_trace_security = { 0x0811c1af, 0x7a07, 0x4a06, { 0x82, 0xed, 0x86, 0x94, 0x55, 0xcd, 0xf7, 0x13 } };

#define WMI_SECURITY_KEY L"SYSTEM\\CurrentControlSet\\Control\\WMI\\Security"

static void guid_value_name(const GUID *guid, WCHAR *name, size_t size)
{
    swprintf(name, size, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             guid->Data1, guid->Data2, guid->Data3, guid->Data4[0], guid->Data4[1], guid->Data4[2],
             guid->Data4[3], guid->Data4[4], guid->Data4[5], guid->Data4[6], guid->Data4[7]);
}

static BYTE *read_descriptor(HKEY key, const WCHAR *name, DWORD *size)
{
    DWORD type;
    BYTE *data;

    *size = 0;
    if (RegQueryValueExW(key, name, NULL, &type, NULL, size) || type != REG_BINARY || !*size) return NULL;
    if (!(data = malloc(*size))) return NULL;
    if (RegQueryValueExW(key, name, NULL, &type, data, size) || !IsValidSecurityDescriptor(data))
    {
        free(data);
        return NULL;
    }
    return data;
}

ULONG EVNTAPI EventAccessQuery(LPGUID Guid, PSECURITY_DESCRIPTOR Buffer, PULONG BufferSize)
{
    WCHAR name[40];
    DWORD size;
    LSTATUS err;
    HKEY key;

    TRACE("%s %p %p\n", debugstr_guid(Guid), Buffer, BufferSize);

    if (!Guid || !BufferSize) err = ERROR_INVALID_PARAMETER;
    else if (!(err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, WMI_SECURITY_KEY, 0, KEY_QUERY_VALUE, &key)))
    {
        size = *BufferSize;
        guid_value_name(Guid, name, ARRAY_SIZE(name));
        err = RegQueryValueExW(key, name, NULL, NULL, Buffer, BufferSize);
        if (err == ERROR_FILE_NOT_FOUND && memcmp(Guid, &default_trace_security, sizeof(GUID)))
        {
            guid_value_name(&default_trace_security, name, ARRAY_SIZE(name));
            *BufferSize = size;
            err = RegQueryValueExW(key, name, NULL, NULL, Buffer, BufferSize);
        }
        if (!err)
        {
            if (!Buffer) err = ERROR_MORE_DATA;
            else if (!RtlValidRelativeSecurityDescriptor(Buffer, *BufferSize, 0)) err = ERROR_INVALID_SECURITY_DESCR;
        }
        RegCloseKey(key);
    }
    if (err) SetLastError(err);
    return err;
}

ULONG EVNTAPI EventAccessRemove(LPGUID Guid)
{
    WCHAR name[40];
    LSTATUS err;
    HKEY key;

    TRACE("%s\n", debugstr_guid(Guid));

    if (!Guid) return ERROR_INVALID_PARAMETER;
    if ((err = RegOpenKeyExW(HKEY_LOCAL_MACHINE, WMI_SECURITY_KEY, 0, KEY_SET_VALUE, &key))) return err;
    guid_value_name(Guid, name, ARRAY_SIZE(name));
    err = RegDeleteValueW(key, name);
    RegCloseKey(key);
    return err;
}

static ULONG build_acl(PACL old, PSID sid, ULONG rights, BOOLEAN allow, BOOL audit, PACL *out)
{
    ULONG size = sizeof(ACL) + (old ? old->AclSize - sizeof(ACL) : 0) +
                 FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(sid);
    PACL acl = malloc(size);
    ULONG i;
    void *ace;

    if (!acl) return ERROR_NOT_ENOUGH_MEMORY;
    if (!InitializeAcl(acl, size, ACL_REVISION)) goto fail;
    if (allow || audit)
    {
        for (i = 0; old && i < old->AceCount; i++)
            if (GetAce(old, i, &ace) && !AddAce(acl, ACL_REVISION, MAXDWORD, ace, ((ACE_HEADER *)ace)->AceSize)) goto fail;
    }
    if (audit)
    {
        if (!AddAuditAccessAce(acl, ACL_REVISION, rights, sid, allow, !allow)) goto fail;
    }
    else if (allow)
    {
        if (!AddAccessAllowedAce(acl, ACL_REVISION, rights, sid)) goto fail;
    }
    else
    {
        if (!AddAccessDeniedAce(acl, ACL_REVISION, rights, sid)) goto fail;
        for (i = 0; old && i < old->AceCount; i++)
            if (GetAce(old, i, &ace) && !AddAce(acl, ACL_REVISION, MAXDWORD, ace, ((ACE_HEADER *)ace)->AceSize)) goto fail;
    }
    *out = acl;
    return ERROR_SUCCESS;

fail:
    free(acl);
    return GetLastError();
}

ULONG EVNTAPI EventAccessControl(LPGUID Guid, ULONG Operation, PSID Sid, ULONG Rights, BOOLEAN AllowOrDeny)
{
    SECURITY_DESCRIPTOR absolute;
    PSECURITY_DESCRIPTOR old = NULL;
    BYTE *relative = NULL;
    PACL old_acl = NULL, new_acl = NULL;
    BOOL present = FALSE, defaulted, audit;
    PSID owner = NULL, group = NULL;
    WCHAR name[40];
    DWORD size = 0, rel_size = 0;
    ULONG err;
    HKEY key;

    TRACE("%s %lu %p %#lx %d\n", debugstr_guid(Guid), Operation, Sid, Rights, AllowOrDeny);

    if (!Guid || !Sid || !IsValidSid(Sid) || Operation > EventSecurityAddSACL) return ERROR_INVALID_PARAMETER;
    audit = Operation == EventSecuritySetSACL || Operation == EventSecurityAddSACL;

    if ((err = RegCreateKeyExW(HKEY_LOCAL_MACHINE, WMI_SECURITY_KEY, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                               NULL, &key, NULL)))
        return err;
    guid_value_name(Guid, name, ARRAY_SIZE(name));
    if (Operation == EventSecurityAddDACL || Operation == EventSecurityAddSACL)
    {
        old = read_descriptor(key, name, &size);
        if (!old)
        {
            WCHAR default_name[40];

            guid_value_name(&default_trace_security, default_name, ARRAY_SIZE(default_name));
            old = read_descriptor(key, default_name, &size);
        }
        if (old)
        {
            if (audit) GetSecurityDescriptorSacl(old, &present, &old_acl, &defaulted);
            else GetSecurityDescriptorDacl(old, &present, &old_acl, &defaulted);
            if (!present) old_acl = NULL;
        }
    }
    else
    {
        old = read_descriptor(key, name, &size);
    }

    if ((err = build_acl(old_acl, Sid, Rights, AllowOrDeny, audit, &new_acl))) goto done;

    InitializeSecurityDescriptor(&absolute, SECURITY_DESCRIPTOR_REVISION);
    if (old)
    {
        PACL other = NULL;
        BOOL other_present = FALSE;

        GetSecurityDescriptorOwner(old, &owner, &defaulted);
        GetSecurityDescriptorGroup(old, &group, &defaulted);
        SetSecurityDescriptorOwner(&absolute, owner, FALSE);
        SetSecurityDescriptorGroup(&absolute, group, FALSE);
        if (audit) GetSecurityDescriptorDacl(old, &other_present, &other, &defaulted);
        else GetSecurityDescriptorSacl(old, &other_present, &other, &defaulted);
        if (other_present)
        {
            if (audit) SetSecurityDescriptorDacl(&absolute, TRUE, other, FALSE);
            else SetSecurityDescriptorSacl(&absolute, TRUE, other, FALSE);
        }
    }
    if (audit) SetSecurityDescriptorSacl(&absolute, TRUE, new_acl, FALSE);
    else SetSecurityDescriptorDacl(&absolute, TRUE, new_acl, FALSE);

    MakeSelfRelativeSD(&absolute, NULL, &rel_size);
    if (!(relative = malloc(rel_size)))
    {
        err = ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    if (!MakeSelfRelativeSD(&absolute, relative, &rel_size))
    {
        err = GetLastError();
        goto done;
    }
    err = RegSetValueExW(key, name, 0, REG_BINARY, relative, rel_size);

done:
    free(relative);
    free(new_acl);
    free(old);
    RegCloseKey(key);
    return err;
}
