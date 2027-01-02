/*
 * Copyright (C) 2023 Mohamad Al-Jaf
 * Copyright (C) 2025 Vibhav Pant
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

#include "cfgmgr32_private.h"
#include "devtext.h"
#include "initguid.h"
#include <drivers/cmapi.h>
#ifdef __LIBERNT__
#include "sddl.h"
#endif

WINE_DEFAULT_DEBUG_CHANNEL(setupapi);

static LSTATUS guid_from_string( const WCHAR *str, GUID *guid )
{
    UNICODE_STRING guid_str;
    RtlInitUnicodeString( &guid_str, str );
    if (RtlGUIDFromString( &guid_str, guid )) return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static const WCHAR *guid_string( const GUID *guid, WCHAR *buffer, UINT length )
{
    swprintf( buffer, length, L"{%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
              guid->Data1, guid->Data2, guid->Data3, guid->Data4[0], guid->Data4[1], guid->Data4[2],
              guid->Data4[3], guid->Data4[4], guid->Data4[5], guid->Data4[6], guid->Data4[7] );
    return buffer;
}

static LSTATUS propkey_from_string( const WCHAR *str, DEVPROPKEY *key )
{
    const WCHAR *pid;
    LSTATUS err;

    if (!(pid = wcsrchr( str, '\\' ))) return ERROR_INVALID_DATA;
    if ((err = guid_from_string( str, &key->fmtid ))) return err;
    if (swscanf( pid + 1, L"%04X", &key->pid ) != 1) return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

static const WCHAR *propkey_string( const DEVPROPKEY *key, const WCHAR *prefix, WCHAR *buffer, UINT length )
{
    swprintf( buffer, length, L"%s{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\\%04X", prefix,
              key->fmtid.Data1, key->fmtid.Data2, key->fmtid.Data3, key->fmtid.Data4[0], key->fmtid.Data4[1], key->fmtid.Data4[2],
              key->fmtid.Data4[3], key->fmtid.Data4[4], key->fmtid.Data4[5], key->fmtid.Data4[6], key->fmtid.Data4[7], key->pid );
    return buffer;
}

static const WCHAR control_classW[]  = L"System\\CurrentControlSet\\Control\\Class\\";
static const WCHAR device_classesW[] = L"System\\CurrentControlSet\\Control\\DeviceClasses\\";
static const WCHAR enum_rootW[]      = L"System\\CurrentControlSet\\Enum\\";

static struct key_cache
{
    HKEY root;
    const WCHAR *prefix;
    UINT prefix_len;
    HKEY hkey;
} cache[] =
{
    { HKEY_LOCAL_MACHINE, control_classW, ARRAY_SIZE(control_classW) - 1, (HKEY)-1 },
    { HKEY_LOCAL_MACHINE, device_classesW, ARRAY_SIZE(device_classesW) - 1, (HKEY)-1 },
    { HKEY_LOCAL_MACHINE, enum_rootW, ARRAY_SIZE(enum_rootW) - 1, (HKEY)-1 },
};

static HKEY cache_root_key( HKEY root, const WCHAR *key, const WCHAR **path )
{
    HKEY hkey;

    for (struct key_cache *entry = cache; entry < cache + ARRAY_SIZE(cache); entry++)
    {
        if (entry->root != root) continue;
        if (wcsnicmp( key, entry->prefix, entry->prefix_len )) continue;
        if (path) *path = key + entry->prefix_len;

#ifdef __LIBERNT__
        /* A caller that may not write the key still reads it: a standard user, a low-integrity or a sandboxed process */
        if (entry->hkey != (HKEY)-1 || RegOpenKeyExW( root, entry->prefix, 0, MAXIMUM_ALLOWED, &hkey )) return entry->hkey;
#else
        if (entry->hkey != (HKEY)-1 || RegOpenKeyExW( root, entry->prefix, 0, KEY_ALL_ACCESS, &hkey )) return entry->hkey;
#endif
        if (InterlockedCompareExchangePointer( (void *)&entry->hkey, hkey, (HKEY)-1 ) != (HKEY)-1) RegCloseKey( hkey );
        return entry->hkey;
    }

    if (path) *path = key;
    return root;
}

static LSTATUS open_key( HKEY root, const WCHAR *key, REGSAM access, BOOL open, HKEY *hkey )
{
    LSTATUS err;

    if ((root = cache_root_key( root, key, &key )) == (HKEY)-1) return ERROR_FILE_NOT_FOUND;
    if (open) return RegOpenKeyExW( root, key, 0, access, hkey );

    err = RegCreateKeyExW( root, key, 0, NULL, 0, access, NULL, hkey, NULL );
    if (err == ERROR_CHILD_MUST_BE_VOLATILE) err = RegCreateKeyExW( root, key, 0, NULL, REG_OPTION_VOLATILE, access, NULL, hkey, NULL );
    return err;
}

#ifdef __LIBERNT__
static LSTATUS query_device_container_id( const WCHAR *instance_id, struct property *prop );

#endif
static LSTATUS query_value( HKEY hkey, const WCHAR *value, WCHAR *buffer, DWORD len )
{
#ifdef __LIBERNT__
    len *= sizeof(WCHAR);
#endif
    return RegQueryValueExW( hkey, value, NULL, NULL, (BYTE *)buffer, &len );
}

static LSTATUS open_enum_key( HKEY root, const WCHAR *key, REGSAM access, BOOL open, HKEY *hkey )
{
    WCHAR path[MAX_PATH];
    swprintf( path, ARRAY_SIZE(path), L"%s%s", enum_rootW, key );
    return open_key( root, path, access, open, hkey );
}

static LSTATUS open_class_key( HKEY root, const WCHAR *key, REGSAM access, BOOL open, HKEY *hkey )
{
    WCHAR path[MAX_PATH];
    swprintf( path, ARRAY_SIZE(path), L"%s%s", control_classW, key );
    return open_key( root, path, access, open, hkey );
}

static LSTATUS open_device_classes_key( HKEY root, const WCHAR *key, REGSAM access, BOOL open, HKEY *hkey )
{
    WCHAR path[MAX_PATH];
    swprintf( path, ARRAY_SIZE(path), L"%s%s", device_classesW, key );
    return open_key( root, path, access, open, hkey );
}

LSTATUS init_property( struct property *prop, const DEVPROPKEY *key, DEVPROPTYPE *type, void *buffer, DWORD *size, BOOL binary )
{
    if (!key) return ERROR_INVALID_PARAMETER;
    if (!(prop->type = type) || !(prop->size = size)) return ERROR_INVALID_USER_BUFFER;
    if (!(prop->buffer = buffer) && (*prop->size)) return ERROR_INVALID_USER_BUFFER;
    prop->flags = binary ? PROP_FLAG_BINARY : 0;
    prop->key = *key;
    prop->reg_type = NULL;
    return ERROR_SUCCESS;
}

static LSTATUS init_registry_property( struct property *prop, const DEVPROPKEY *base, UINT property, DWORD *type, void *buffer, DWORD *size, BOOL ansi )
{
    if (!(prop->size = size)) return ERROR_INVALID_USER_BUFFER;
    if (!(prop->buffer = buffer) && (*prop->size)) return ERROR_INVALID_USER_BUFFER;
    prop->type = NULL;
    prop->flags = ansi ? PROP_FLAG_ANSI : 0;
    memcpy( &prop->key, base, sizeof(prop->key) );
    prop->key.pid = property + 1;
    prop->reg_type = type;
    return ERROR_SUCCESS;
}

static LSTATUS query_property( HKEY root, const WCHAR *prefix, DEVPROPTYPE type, struct property *prop )
{
    WCHAR path[MAX_PATH];
    ULONG reg_type;
    LSTATUS err;
    HKEY hkey;

    if (!(err = open_key( root, propkey_string( &prop->key, prefix, path, ARRAY_SIZE(path) ), KEY_QUERY_VALUE, TRUE, &hkey )))
    {
        if (!memcmp( &prop->key, &DEVPKEY_Device_BusReportedDeviceDesc, sizeof(prop->key) ))
            err = LntQueryDeviceText( hkey, NULL, FALSE, &reg_type, prop->buffer, prop->size );
        else
            err = RegQueryValueExW( hkey, NULL, NULL, &reg_type, prop->buffer, prop->size );
        if (type == DEVPROP_TYPE_EMPTY) type = reg_type & 0xffff;
        RegCloseKey( hkey );
    }

    if (!err && !prop->buffer) err = ERROR_MORE_DATA;
    if ((!err || err == ERROR_MORE_DATA) && prop->type) *prop->type = type;
    if (err == ERROR_FILE_NOT_FOUND) return ERROR_NOT_FOUND;
    return err;
}

static LSTATUS query_named_property( HKEY hkey, const WCHAR *nameW, DEVPROPTYPE type, struct property *prop )
{
#ifdef __LIBERNT__
    DWORD local_type = REG_NONE, *reg_type = &local_type;
#else
    DWORD *reg_type = prop->reg_type;
#endif
    LSTATUS err;

    if (nameW && (!wcscmp( nameW, L"DeviceDesc" ) || !wcscmp( nameW, L"LocationInformation" )))
        err = LntQueryDeviceText( hkey, nameW, prop->flags & PROP_FLAG_ANSI, reg_type, prop->buffer, prop->size );
    else if (prop->flags & PROP_FLAG_ANSI)
    {
        char nameA[MAX_PATH];
        if (nameW) WideCharToMultiByte( CP_ACP, 0, nameW, -1, nameA, sizeof(nameA), NULL, NULL );
        err = RegQueryValueExA( hkey, nameW ? nameA : NULL, NULL, reg_type, prop->buffer, prop->size );
    }
    else if (type == DEVPROP_TYPE_GUID && (prop->flags & PROP_FLAG_BINARY))
    {
        WCHAR buffer[39];
        DWORD len = *prop->size >= sizeof(GUID) ? sizeof(buffer) : 0;

        if (!(err = RegQueryValueExW( hkey, nameW, NULL, reg_type, (BYTE *)buffer, &len )))
            err = guid_from_string( buffer, prop->buffer );
        *prop->size = sizeof(GUID);
    }
    else
    {
        err = RegQueryValueExW( hkey, nameW, NULL, reg_type, prop->buffer, prop->size );
    }

#ifdef __LIBERNT__
    if ((!err || err == ERROR_MORE_DATA) && prop->reg_type) *prop->reg_type = local_type;
#endif
    if (!err && !prop->buffer) err = ERROR_MORE_DATA;
    if ((!err || err == ERROR_MORE_DATA) && prop->type) *prop->type = type;
    if (err == ERROR_FILE_NOT_FOUND) return ERROR_NOT_FOUND;
    return err;
}

static LSTATUS return_property( struct property *prop, DEVPROPTYPE type, const void *buffer, UINT size )
{
    LSTATUS err = *prop->size >= size ? ERROR_SUCCESS : ERROR_MORE_DATA;
    if (!err && prop->buffer) memcpy( prop->buffer, buffer, size );
    *prop->size = size;
    *prop->type = type;
    return err;
}

static LSTATUS return_property_bool( struct property *prop, DEVPROP_BOOLEAN value )
{
    return return_property( prop, DEVPROP_TYPE_BOOLEAN, &value, sizeof(value) );
}

static LSTATUS return_property_string( struct property *prop, const WCHAR *value )
{
    return return_property( prop, DEVPROP_TYPE_STRING, value, (wcslen( value ) + 1) * sizeof(WCHAR) );
}

static LSTATUS enum_objects_size( HKEY hkey, const void *object, const WCHAR *path, UINT path_len, void *context )
{
    UINT *total = context;
    *total += WideCharToMultiByte( CP_ACP, 0, path, path_len, NULL, 0, 0, 0 );
    return ERROR_SUCCESS;
}

struct enum_objects_append_params
{
    WCHAR *buffer;
    UINT len;
};

static LSTATUS enum_objects_append( HKEY hkey, const void *object, const WCHAR *path, UINT path_len, void *context )
{
    struct enum_objects_append_params *params = context;

    if (path_len > params->len) return ERROR_MORE_DATA;
    memcpy( params->buffer, path, path_len * sizeof(WCHAR) );
    params->buffer += path_len;
    params->len -= path_len;

    return ERROR_SUCCESS;
}

struct property_desc
{
    const DEVPROPKEY *key;
    DEVPROPTYPE       type;
    const WCHAR      *name;
};

#ifdef __LIBERNT__
static const struct property_desc class_properties[] =
{
    { &DEVPKEY_DeviceClass_ClassName,          DEVPROP_TYPE_STRING,                     L"Class" },
    { &DEVPKEY_DeviceClass_Name,               DEVPROP_TYPE_STRING,                     L"" },
    { &DEVPKEY_DeviceClass_UpperFilters,       DEVPROP_TYPE_STRING_LIST,                L"UpperFilters" },
    { &DEVPKEY_DeviceClass_LowerFilters,       DEVPROP_TYPE_STRING_LIST,                L"LowerFilters" },
    { &DEVPKEY_DeviceClass_Security,           DEVPROP_TYPE_SECURITY_DESCRIPTOR,        L"Security" },
    { &DEVPKEY_DeviceClass_SecuritySDS,        DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING, L"SecuritySDS" },
    { &DEVPKEY_DeviceClass_DevType,            DEVPROP_TYPE_UINT32,                     L"DevType" },
    { &DEVPKEY_DeviceClass_Exclusive,          DEVPROP_TYPE_BOOLEAN,                    L"Exclusive" },
    { &DEVPKEY_DeviceClass_Characteristics,    DEVPROP_TYPE_UINT32,                     L"Characteristics" },
    { &DEVPKEY_DeviceClass_Icon,               DEVPROP_TYPE_STRING },
    { &DEVPKEY_DeviceClass_ClassInstaller,     DEVPROP_TYPE_STRING,                     L"Installer32" },
    { &DEVPKEY_DeviceClass_PropPageProvider,   DEVPROP_TYPE_STRING,                     L"EnumPropPages32" },
    { &DEVPKEY_DeviceClass_NoInstallClass,     DEVPROP_TYPE_BOOLEAN,                    L"NoInstallClass" },
    { &DEVPKEY_DeviceClass_NoDisplayClass,     DEVPROP_TYPE_BOOLEAN,                    L"NoDisplayClass" },
    { &DEVPKEY_DeviceClass_SilentInstall,      DEVPROP_TYPE_BOOLEAN,                    L"SilentInstall" },
    { &DEVPKEY_DeviceClass_NoUseClass,         DEVPROP_TYPE_BOOLEAN,                    L"NoUseClass" },
    { &DEVPKEY_DeviceClass_DefaultService,     DEVPROP_TYPE_STRING,                     L"Default Service" },
    { &DEVPKEY_DeviceClass_IconPath,           DEVPROP_TYPE_STRING_LIST,                L"IconPath" },
    { &DEVPKEY_NAME,                           DEVPROP_TYPE_STRING,                     L"" },
    { &DEVPKEY_DeviceClass_DHPRebalanceOptOut, DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_DeviceClass_ClassCoInstallers,  DEVPROP_TYPE_STRING_LIST },
};
#else
static const struct property_desc class_properties[] =
{
    { &DEVPKEY_DeviceClass_ClassName,          DEVPROP_TYPE_STRING,                     L"Class" },
    { &DEVPKEY_DeviceClass_Name,               DEVPROP_TYPE_STRING,                     L"" },
    { &DEVPKEY_NAME,                           DEVPROP_TYPE_STRING,                     L"" },
    /* ansi-compatible CM_CRP properties */
    { &DEVPKEY_DeviceClass_UpperFilters,       DEVPROP_TYPE_STRING,                     L"UpperFilters" },
    { &DEVPKEY_DeviceClass_LowerFilters,       DEVPROP_TYPE_STRING,                     L"LowerFilters" },
    { &DEVPKEY_DeviceClass_Security,           DEVPROP_TYPE_SECURITY_DESCRIPTOR,        L"Security" },
    { &DEVPKEY_DeviceClass_SecuritySDS,        DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING, L"SecuritySDS" },
    { &DEVPKEY_DeviceClass_DevType,            DEVPROP_TYPE_UINT32,                     L"DevType" },
    { &DEVPKEY_DeviceClass_Exclusive,          DEVPROP_TYPE_BOOLEAN,                    L"Exclusive" },
    { &DEVPKEY_DeviceClass_Characteristics,    DEVPROP_TYPE_INT32,                      L"Characteristics" },
    /* unicode-only properties */
    { &DEVPKEY_DeviceClass_Icon,               DEVPROP_TYPE_STRING },
    { &DEVPKEY_DeviceClass_ClassInstaller,     DEVPROP_TYPE_STRING,                     L"Installer32" },
    { &DEVPKEY_DeviceClass_DefaultService,     DEVPROP_TYPE_STRING,                     L"Default Service" },
    { &DEVPKEY_DeviceClass_IconPath,           DEVPROP_TYPE_STRING_LIST,                L"IconPath" },
    { &DEVPKEY_DeviceClass_NoDisplayClass,     DEVPROP_TYPE_BOOLEAN,                    L"NoDisplayClass" },
    { &DEVPKEY_DeviceClass_NoInstallClass,     DEVPROP_TYPE_BOOLEAN,                    L"NoInstallClass" },
    { &DEVPKEY_DeviceClass_NoUseClass,         DEVPROP_TYPE_BOOLEAN,                    L"NoUseClass" },
    { &DEVPKEY_DeviceClass_PropPageProvider,   DEVPROP_TYPE_STRING,                     L"EnumPropPages32" },
    { &DEVPKEY_DeviceClass_SilentInstall,      DEVPROP_TYPE_BOOLEAN,                    L"SilentInstall" },
    { &DEVPKEY_DeviceClass_DHPRebalanceOptOut, DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_DeviceClass_ClassCoInstallers,  DEVPROP_TYPE_STRING_LIST },
};
#endif

#ifdef __LIBERNT__
static LSTATUS return_registry_property( struct property *prop, DEVPROPTYPE type, DWORD reg_type, const void *data, DWORD size )
{
    LSTATUS err = *prop->size >= size ? ERROR_SUCCESS : ERROR_MORE_DATA;

    if (!err && prop->buffer) memcpy( prop->buffer, data, size );
    *prop->size = size;
    if (prop->type) *prop->type = type;
    if (prop->reg_type) *prop->reg_type = reg_type;
    return err;
}

static LSTATUS query_class_security_string( HKEY props_key, struct property *prop )
{
    BYTE stack_buffer[256], *sd = stack_buffer;
    DWORD size = sizeof(stack_buffer), type;
    WCHAR *sddl = NULL;
    ULONG sddl_len = 0;
    LSTATUS err;

    err = RegQueryValueExW( props_key, L"Security", NULL, &type, sd, &size );
    if (err == ERROR_MORE_DATA)
    {
        if (!(sd = malloc( size ))) return ERROR_OUTOFMEMORY;
        err = RegQueryValueExW( props_key, L"Security", NULL, &type, sd, &size );
    }
    if (!err && (type != REG_BINARY || !IsValidSecurityDescriptor( sd ))) err = ERROR_NOT_FOUND;
    if (!err && !ConvertSecurityDescriptorToStringSecurityDescriptorW( sd, SDDL_REVISION_1,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION,
            &sddl, &sddl_len ))
        err = ERROR_NOT_FOUND;
    if (sd != stack_buffer) free( sd );
    if (err) return err == ERROR_FILE_NOT_FOUND ? ERROR_NOT_FOUND : err;

    if (prop->flags & PROP_FLAG_ANSI)
    {
        DWORD lenA = WideCharToMultiByte( CP_ACP, 0, sddl, -1, NULL, 0, NULL, NULL );
        char *sddlA = malloc( lenA );

        if (!sddlA) err = ERROR_OUTOFMEMORY;
        else
        {
            WideCharToMultiByte( CP_ACP, 0, sddl, -1, sddlA, lenA, NULL, NULL );
            err = return_registry_property( prop, DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING, REG_SZ, sddlA, lenA );
            free( sddlA );
        }
    }
    else err = return_registry_property( prop, DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING, REG_SZ, sddl, (wcslen( sddl ) + 1) * sizeof(WCHAR) );

    LocalFree( sddl );
    return err;
}

static LSTATUS query_class_device_property( HKEY hkey, const struct property_desc *desc, struct property *prop )
{
    const WCHAR *name = NULL;
    HKEY props_key;
    LSTATUS err;

    if (!memcmp( desc->key, &DEVPKEY_DeviceClass_Security, sizeof(*desc->key) )) name = L"Security";
    else if (!memcmp( desc->key, &DEVPKEY_DeviceClass_DevType, sizeof(*desc->key) )) name = L"DeviceType";
    else if (!memcmp( desc->key, &DEVPKEY_DeviceClass_Exclusive, sizeof(*desc->key) )) name = L"Exclusive";
    else if (!memcmp( desc->key, &DEVPKEY_DeviceClass_Characteristics, sizeof(*desc->key) )) name = L"DeviceCharacteristics";

    if (open_key( hkey, L"Properties", KEY_QUERY_VALUE, TRUE, &props_key )) return ERROR_NOT_FOUND;
    if (!name) err = query_class_security_string( props_key, prop );
    else if (desc->type == DEVPROP_TYPE_BOOLEAN && !prop->reg_type)
    {
        DWORD value = 0, size = sizeof(value);
        DEVPROP_BOOLEAN flag;

        if ((err = RegQueryValueExW( props_key, name, NULL, NULL, (BYTE *)&value, &size ))) err = ERROR_NOT_FOUND;
        else
        {
            flag = value ? DEVPROP_TRUE : DEVPROP_FALSE;
            err = return_registry_property( prop, DEVPROP_TYPE_BOOLEAN, REG_DWORD, &flag, sizeof(flag) );
        }
    }
    else err = query_named_property( props_key, name, desc->type, prop );
    RegCloseKey( props_key );
    return err;
}

static LSTATUS query_class_flag_property( HKEY hkey, const struct property_desc *desc, struct property *prop )
{
    WCHAR value[16];
    DWORD size = sizeof(value) - sizeof(WCHAR), type;
    DEVPROP_BOOLEAN flag;

    if (RegQueryValueExW( hkey, desc->name, NULL, &type, (BYTE *)value, &size ) || type != REG_SZ) return ERROR_NOT_FOUND;
    value[size / sizeof(WCHAR)] = 0;
    flag = wcstol( value, NULL, 10 ) ? DEVPROP_TRUE : DEVPROP_FALSE;
    return return_registry_property( prop, DEVPROP_TYPE_BOOLEAN, REG_SZ, &flag, sizeof(flag) );
}
#endif

static LSTATUS query_class_property( HKEY hkey, struct property *prop )
{
    for (UINT i = 0; i < ARRAY_SIZE(class_properties); i++)
    {
        const struct property_desc *desc = class_properties + i;
        if (memcmp( desc->key, &prop->key, sizeof(prop->key) )) continue;
#ifdef __LIBERNT__
        if (!memcmp( desc->key, &DEVPKEY_DeviceClass_Security, sizeof(desc->key->fmtid) ) &&
            desc->key->pid >= DEVPKEY_DeviceClass_Security.pid)
            return query_class_device_property( hkey, desc, prop );
        if (desc->name && desc->type == DEVPROP_TYPE_BOOLEAN && !prop->reg_type)
            return query_class_flag_property( hkey, desc, prop );
#endif
        if (!desc->name) return query_property( hkey, L"Properties\\", desc->type, prop );
        return query_named_property( hkey, desc->name, desc->type, prop );
    }

    if (!memcmp( &DEVPKEY_DeviceClass_UpperFilters, &prop->key, sizeof(prop->key.fmtid) ))
    {
        FIXME( "property %#lx not implemented\n", prop->key.pid - 1 );
        return ERROR_UNKNOWN_PROPERTY;
    }

    return query_property( hkey, L"Properties\\", DEVPROP_TYPE_EMPTY, prop );
}

#ifdef __LIBERNT__
static LSTATUS get_interface_class_property( const GUID *class, struct property *prop )
{
    WCHAR path[39];
    LSTATUS err;
    HKEY hkey;

    guid_string( class, path, ARRAY_SIZE(path) );
    if (!(err = open_device_classes_key( HKEY_LOCAL_MACHINE, path, KEY_QUERY_VALUE, TRUE, &hkey )))
    {
        err = query_property( hkey, L"Properties\\", DEVPROP_TYPE_EMPTY, prop );
        RegCloseKey( hkey );
    }

    if (err && err != ERROR_MORE_DATA) *prop->size = 0;
    return err;
}
#endif

static LSTATUS get_class_property( const GUID *class, struct property *prop )
{
    WCHAR path[39];
    LSTATUS err;
    HKEY hkey;

    guid_string( class, path, ARRAY_SIZE(path) );
    if (!(err = open_class_key( HKEY_LOCAL_MACHINE, path, KEY_QUERY_VALUE, TRUE, &hkey )))
    {
        err = query_class_property( hkey, prop );
#ifdef __LIBERNT__
        if (err == ERROR_FILE_NOT_FOUND) err = ERROR_NOT_FOUND;
#endif
        RegCloseKey( hkey );
    }

    if (err && err != ERROR_MORE_DATA) *prop->size = 0;
    return err;
}

static LSTATUS enum_class_property_keys( HKEY hkey, DEVPROPKEY *buffer, ULONG *size )
{
    ULONG capacity = *size, count = 0;
    LSTATUS err = ERROR_SUCCESS;
    HKEY props_key;

#ifdef __LIBERNT__
    for (UINT i = 0; i < ARRAY_SIZE(class_properties); i++)
    {
        const struct property_desc *desc = class_properties + i;
        struct property prop;
        DEVPROPTYPE type;
        DWORD len = 0;
        LSTATUS res;

        if (!memcmp( desc->key, &DEVPKEY_DeviceClass_SecuritySDS, sizeof(*desc->key) )) continue;
        init_property( &prop, desc->key, &type, NULL, &len, TRUE );
        res = query_class_property( hkey, &prop );
        if (res && res != ERROR_MORE_DATA) continue;
        if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
        else buffer[count - 1] = *desc->key;
    }

    if (!open_key( hkey, L"Properties", KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, TRUE, &props_key ))
    {
        WCHAR name[MAX_PATH];
        for (ULONG i = 0, len = ARRAY_SIZE(name); !RegEnumValueW( props_key, i, name, &len, 0, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(name))
        {
            DEVPROPKEY key;
            UINT j;

            if (propkey_from_string( name, &key )) continue;
            for (j = 0; j < ARRAY_SIZE(class_properties); j++)
                if (!memcmp( class_properties[j].key, &key, sizeof(key) )) break;
            if (j < ARRAY_SIZE(class_properties)) continue;
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else buffer[count - 1] = key;
        }
        for (ULONG i = 0, len = ARRAY_SIZE(name); !RegEnumKeyExW( props_key, i, name, &len, NULL, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(name))
        {
            WCHAR pid_name[16];
            HKEY fmtid_key;
            DEVPROPKEY key;

            if (guid_from_string( name, &key.fmtid )) continue;
            if (open_key( props_key, name, KEY_ENUMERATE_SUB_KEYS, TRUE, &fmtid_key )) continue;
            for (ULONG k = 0, pid_len = ARRAY_SIZE(pid_name); !RegEnumKeyExW( fmtid_key, k, pid_name, &pid_len, NULL, NULL, NULL, NULL ); k++, pid_len = ARRAY_SIZE(pid_name))
            {
                UINT j;

                if (swscanf( pid_name, L"%04X", &key.pid ) != 1) continue;
                for (j = 0; j < ARRAY_SIZE(class_properties); j++)
                    if (!memcmp( class_properties[j].key, &key, sizeof(key) )) break;
                if (j < ARRAY_SIZE(class_properties)) continue;
                if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
                else buffer[count - 1] = key;
            }
            RegCloseKey( fmtid_key );
        }
        RegCloseKey( props_key );
    }
#else
    for (UINT i = 0; i < ARRAY_SIZE(class_properties); i++)
    {
        const struct property_desc *desc = class_properties + i;
        if (desc->name && !RegQueryValueExW( hkey, desc->name, NULL, NULL, NULL, NULL ))
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else buffer[count - 1] = *desc->key;
        }
    }

    if (!open_key( hkey, L"Properties", KEY_QUERY_VALUE, TRUE, &props_key ))
    {
        WCHAR name[MAX_PATH];
        for (ULONG i = 0, len = ARRAY_SIZE(name); !RegEnumValueW( props_key, i, name, &len, 0, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(name))
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else err = propkey_from_string( name, buffer + count - 1 );
        }
        RegCloseKey( props_key );
    }
#endif

    *size = count;
    return err;
}

static LSTATUS get_class_property_keys( const GUID *class, DEVPROPKEY *buffer, ULONG *size )
{
    WCHAR path[39];
    LSTATUS err;
    HKEY hkey;

    guid_string( class, path, ARRAY_SIZE(path) );
    if ((err = open_class_key( HKEY_LOCAL_MACHINE, path, KEY_ALL_ACCESS, TRUE, &hkey ))) return err;
    err = enum_class_property_keys( hkey, buffer, size );
    RegCloseKey( hkey );

    return err;
}

LSTATUS init_device_interface( struct device_interface *iface, const WCHAR *name )
{
    WCHAR *tmp;
    UINT len;

    if (wcsncmp( name, L"\\\\?\\", 4 )) return ERROR_FILE_NOT_FOUND;
    len = swprintf( iface->name, MAX_PATH, L"##?#%s", name + 4 );

    if ((tmp = wcschr( iface->name, '\\' ))) *tmp++ = 0;
    else tmp = iface->name + len;
    swprintf( iface->refstr, MAX_PATH, L"#%s", tmp );

    if (!(tmp = wcsrchr( iface->name, '#' ))) return ERROR_FILE_NOT_FOUND;
    return guid_from_string( wcscpy( iface->class, tmp + 1 ), &iface->class_guid );
}

LSTATUS open_device_interface_key( const struct device_interface *iface, REGSAM access, BOOL open, HKEY *hkey )
{
    WCHAR path[MAX_PATH];
    swprintf( path, ARRAY_SIZE(path), L"%s\\%s", iface->class, iface->name );
    return open_device_classes_key( HKEY_LOCAL_MACHINE, path, access, open, hkey );
}

#ifdef __LIBERNT__
static ULONG device_interface_path( const WCHAR *instance, const struct device_interface *iface, WCHAR *path, ULONG size )
{
    return (iface->refstr[0] == '#' && iface->refstr[1]) ?
        swprintf( path, size, L"\\\\?\\%s#%s\\%s", instance, iface->class, iface->refstr + 1 ) :
        swprintf( path, size, L"\\\\?\\%s#%s", instance, iface->class );
}

/* The kernel lists the \\??\\ form of the paths, so the prefix is not compared */
static BOOL interface_path_in_list( const WCHAR *list, const WCHAR *path )
{
    if (wcslen( path ) <= 4) return FALSE;
    for (; list && *list; list += wcslen( list ) + 1)
        if (wcslen( list ) > 4 && !wcsicmp( list + 4, path + 4 )) return TRUE;
    return FALSE;
}

/* An interface is enabled while the kernel lists it as present */
static DEVPROP_BOOLEAN device_interface_enabled( HKEY hkey, const struct device_interface *iface )
{
    WCHAR instance[MAX_PATH], path[MAX_PATH], *tmp, *present;
    DEVPROP_BOOLEAN ret;

    if (query_value( hkey, L"DeviceInstance", instance, ARRAY_SIZE(instance) )) return DEVPROP_FALSE;
    for (tmp = wcschr( instance, '\\' ); tmp; tmp = wcschr( tmp, '\\' )) *tmp = '#';
    device_interface_path( instance, iface, path, ARRAY_SIZE(path) );

    present = CfgmgrGetPresentInterfaceList( (GUID *)&iface->class_guid );
    ret = interface_path_in_list( present, path ) ? DEVPROP_TRUE : DEVPROP_FALSE;
    HeapFree( GetProcessHeap(), 0, present );
    return ret;
}
#else
static DEVPROP_BOOLEAN device_interface_enabled( HKEY hkey, const struct device_interface *iface )
{
    DWORD linked, linked_size = sizeof(linked);
    WCHAR control[MAX_PATH];

    swprintf( control, ARRAY_SIZE(control), L"%s\\Control", iface->refstr );
    if (RegGetValueW( hkey, control, L"Linked", RRF_RT_DWORD, NULL, &linked, &linked_size )) return DEVPROP_FALSE;
    return linked ? DEVPROP_TRUE : DEVPROP_FALSE;
}
#endif

static LSTATUS enum_class_device_interfaces( HKEY root, struct device_interface *iface, DEVINSTID_W instance_id, BOOL all,
                                             enum_objects_cb callback, void *context )
{
    LSTATUS err = ERROR_SUCCESS;
    HKEY iface_key;
#ifdef __LIBERNT__
    WCHAR *present = all ? NULL : CfgmgrGetPresentInterfaceList( &iface->class_guid );
#endif

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, iface->name, ARRAY_SIZE(iface->name) )); i++)
    {
        WCHAR *tmp, instance[MAX_PATH], path[MAX_PATH];

        if (iface->name[0] != '#') continue;
        if (open_key( root, iface->name, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, TRUE, &iface_key )) continue;

        if (!query_value( iface_key, L"DeviceInstance", instance, ARRAY_SIZE(instance) ) &&
            (!instance_id || !wcsicmp( instance_id, instance )))
        {
            for (tmp = wcschr( instance, '\\' ); tmp; tmp = wcschr( tmp, '\\' )) *tmp = '#';
            for (UINT j = 0; !err && !(err = RegEnumKeyW( iface_key, j, iface->refstr, ARRAY_SIZE(iface->refstr) )); j++)
            {
                if (iface->refstr[0] != '#') continue;
#ifdef __LIBERNT__
                ULONG len = device_interface_path( instance, iface, path, ARRAY_SIZE(path) );
                if (all || interface_path_in_list( present, path )) err = callback( iface_key, iface, path, len + 1, context );
#else
                ULONG len = swprintf( path, ARRAY_SIZE(path), L"\\\\?\\%s%s%s", instance, iface->refstr, iface->class );
                if (all || device_interface_enabled( iface_key, iface )) err = callback( iface_key, iface, path, len + 1, context );
#endif
            }
            if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;
        }

        RegCloseKey( iface_key );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;
#ifdef __LIBERNT__
    HeapFree( GetProcessHeap(), 0, present );
#endif

    return err;
}

#ifdef __LIBERNT__
LSTATUS enum_device_interfaces_filtered( BOOL all, const GUID *class_guid, const WCHAR *instance_id,
                                         enum_objects_cb callback, void *context )
{
    struct device_interface iface;
    LSTATUS err = ERROR_SUCCESS;
    HKEY root, class_key;

    if ((root = cache_root_key( HKEY_LOCAL_MACHINE, device_classesW, NULL )) == (HKEY)-1) return ERROR_FILE_NOT_FOUND;

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, iface.class, ARRAY_SIZE(iface.class) )); i++)
    {
        if (guid_from_string( iface.class, &iface.class_guid )) continue;
        if (class_guid && !IsEqualGUID( class_guid, &iface.class_guid )) continue;
        if (open_key( root, iface.class, KEY_ENUMERATE_SUB_KEYS, TRUE, &class_key )) continue;
        err = enum_class_device_interfaces( class_key, &iface, (DEVINSTID_W)instance_id, all, callback, context );
        RegCloseKey( class_key );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;

    return err;
}

#endif
LSTATUS enum_device_interfaces( BOOL all, enum_objects_cb callback, void *context )
{
    struct device_interface iface;
    LSTATUS err = ERROR_SUCCESS;
    HKEY root, class_key;

    if ((root = cache_root_key( HKEY_LOCAL_MACHINE, device_classesW, NULL )) == (HKEY)-1) return ERROR_FILE_NOT_FOUND;

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, iface.class, ARRAY_SIZE(iface.class) )); i++)
    {
        if (guid_from_string( iface.class, &iface.class_guid )) continue;
        if (open_key( root, iface.class, KEY_ENUMERATE_SUB_KEYS, TRUE, &class_key )) continue;
        err = enum_class_device_interfaces( class_key, &iface, NULL, all, callback, context );
        RegCloseKey( class_key );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;

    return err;
}

#ifdef __LIBERNT__
struct interface_paths
{
    WCHAR **paths;
    UINT count;
    UINT capacity;
};

static LSTATUS collect_interface_path( HKEY hkey, const void *object, const WCHAR *path, UINT path_len, void *context )
{
    struct interface_paths *list = context;

    if (list->count == list->capacity)
    {
        UINT capacity = list->capacity ? list->capacity * 2 : 16;
        WCHAR **paths;

        if (!(paths = realloc( list->paths, capacity * sizeof(*paths) ))) return ERROR_OUTOFMEMORY;
        list->paths = paths;
        list->capacity = capacity;
    }
    if (!(list->paths[list->count] = wcsdup( path ))) return ERROR_OUTOFMEMORY;
    list->count++;
    return ERROR_SUCCESS;
}

static UINT interface_rank( const WCHAR *order, const WCHAR *path )
{
    UINT rank = 0;

    if (wcslen( path ) <= 4) return ~0u;
    for (; *order; order += wcslen( order ) + 1, rank++)
        if (wcslen( order ) > 4 && !wcsicmp( order + 4, path + 4 )) return rank;
    return ~0u;
}

static LSTATUS enum_present_device_interfaces( GUID *class, HKEY class_key, struct device_interface *iface, DEVINSTID_W instance_id,
                                               enum_objects_cb callback, void *context )
{
    struct interface_paths list = {0};
    UINT *ranks = NULL, i, j;
    WCHAR *order;
    LSTATUS err;

    if (!(order = CfgmgrGetPresentInterfaceList( class )))
        return enum_class_device_interfaces( class_key, iface, instance_id, FALSE, callback, context );

    err = enum_class_device_interfaces( class_key, iface, instance_id, FALSE, collect_interface_path, &list );
    if (!err && list.count && !(ranks = malloc( list.count * sizeof(*ranks) ))) err = ERROR_OUTOFMEMORY;
    if (!err)
    {
        for (i = 0; i < list.count; i++)
        {
            WCHAR *path = list.paths[i];
            UINT rank = interface_rank( order, path );

            for (j = i; j > 0 && ranks[j - 1] > rank; j--)
            {
                ranks[j] = ranks[j - 1];
                list.paths[j] = list.paths[j - 1];
            }
            ranks[j] = rank;
            list.paths[j] = path;
        }
        for (i = 0; !err && i < list.count; i++)
            err = callback( NULL, NULL, list.paths[i], wcslen( list.paths[i] ) + 1, context );
    }

    for (i = 0; i < list.count; i++) free( list.paths[i] );
    free( list.paths );
    free( ranks );
    HeapFree( GetProcessHeap(), 0, order );
    return err;
}
#endif

static LSTATUS enum_device_interface_list( GUID *class, DEVINSTID_W instance_id, BOOL all, enum_objects_cb callback, void *context )
{
    struct device_interface iface;
    HKEY class_key;
    LSTATUS err;

    if (instance_id && !*instance_id) instance_id = NULL;

    guid_string( class, iface.class, ARRAY_SIZE(iface.class) );
#ifdef __LIBERNT__
    iface.class_guid = *class;
    err = open_device_classes_key( HKEY_LOCAL_MACHINE, iface.class, KEY_ENUMERATE_SUB_KEYS, TRUE, &class_key );
    if (err == ERROR_FILE_NOT_FOUND)
    {
        callback( NULL, NULL, L"", 1, context );
        return ERROR_SUCCESS;
    }
    if (err) return err;
    if (!all) err = enum_present_device_interfaces( class, class_key, &iface, instance_id, callback, context );
    else
#else
    if ((err = open_device_classes_key( HKEY_LOCAL_MACHINE, iface.class, KEY_ENUMERATE_SUB_KEYS, TRUE, &class_key ))) return err;
#endif
    err = enum_class_device_interfaces( class_key, &iface, instance_id, all, callback, context );
    RegCloseKey( class_key );

    if (!err) callback( NULL, NULL, L"", 1, context );
    return err;
}

static const struct property_desc device_interface_properties[] =
{
    { &DEVPKEY_Device_ContainerId,                          DEVPROP_TYPE_GUID },
    { &DEVPKEY_DeviceInterface_FriendlyName,                DEVPROP_TYPE_STRING,        L"FriendlyName" },
};

LSTATUS query_device_interface_property( HKEY hkey, const struct device_interface *iface, struct property *prop )
{
    WCHAR prefix[MAX_PATH];

    if (!memcmp( &DEVPKEY_DeviceInterface_Enabled, &prop->key, sizeof(prop->key) ))
        return return_property_bool( prop, device_interface_enabled( hkey, iface ) );
    if (!memcmp( &DEVPKEY_Device_InstanceId, &prop->key, sizeof(prop->key) ))
        return query_named_property( hkey, L"DeviceInstance", DEVPROP_TYPE_STRING, prop );
    if (!memcmp( &DEVPKEY_DeviceInterface_ClassGuid, &prop->key, sizeof(prop->key) ))
        return return_property( prop, DEVPROP_TYPE_GUID, &iface->class_guid, sizeof(iface->class_guid) );
#ifdef __LIBERNT__
    if (!memcmp( &DEVPKEY_DeviceInterface_ReferenceString, &prop->key, sizeof(prop->key) ))
    {
        if (!iface->refstr[1]) return ERROR_NOT_FOUND;
        return return_property( prop, DEVPROP_TYPE_STRING, iface->refstr + 1, (wcslen( iface->refstr + 1 ) + 1) * sizeof(WCHAR) );
    }
    if (!memcmp( &DEVPKEY_Device_ContainerId, &prop->key, sizeof(prop->key) ))
    {
        WCHAR instance_id[MAX_DEVICE_ID_LEN];

        if (query_value( hkey, L"DeviceInstance", instance_id, ARRAY_SIZE(instance_id) )) return ERROR_NOT_FOUND;
        return query_device_container_id( instance_id, prop );
    }
#endif

    swprintf( prefix, ARRAY_SIZE(prefix), L"%s\\Properties\\", iface->refstr );
    for (UINT i = 0; i < ARRAY_SIZE(device_interface_properties); i++)
    {
        const struct property_desc *desc = device_interface_properties + i;
        if (memcmp( desc->key, &prop->key, sizeof(prop->key) )) continue;
        if (!desc->name) return query_property( hkey, prefix, desc->type, prop );
#ifdef __LIBERNT__
        {
            WCHAR params[MAX_PATH];
            HKEY params_key;
            LSTATUS err;

            swprintf( params, ARRAY_SIZE(params), L"%s\\Device Parameters", iface->refstr );
            if ((err = open_key( hkey, params, KEY_QUERY_VALUE, TRUE, &params_key ))) return err;
            err = query_named_property( params_key, desc->name, desc->type, prop );
            RegCloseKey( params_key );
            return err;
        }
#else
        return query_named_property( hkey, desc->name, desc->type, prop );
#endif
    }

    return query_property( hkey, prefix, DEVPROP_TYPE_EMPTY, prop );
}

static LSTATUS get_device_interface_property( const struct device_interface *iface, struct property *prop )
{
    LSTATUS err;
    HKEY hkey;

    if (!(err = open_device_interface_key( iface, KEY_QUERY_VALUE, TRUE, &hkey )))
    {
        err = query_device_interface_property( hkey, iface, prop );
        RegCloseKey( hkey );
    }

    if (err && err != ERROR_MORE_DATA) *prop->size = 0;
    return err;
}

LSTATUS enum_device_interface_property_keys( HKEY hkey, const struct device_interface *iface, DEVPROPKEY *buffer, ULONG *size )
{
    ULONG capacity = *size, count = 0;
    LSTATUS err = ERROR_SUCCESS;
    WCHAR path[MAX_PATH];
    HKEY props_key;

    if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
    else buffer[count - 1] = DEVPKEY_DeviceInterface_Enabled;
    if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
    else buffer[count - 1] = DEVPKEY_Device_InstanceId;
    if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
    else buffer[count - 1] = DEVPKEY_DeviceInterface_ClassGuid;

#ifdef __LIBERNT__
    if (iface->refstr[1])
    {
        if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
        else buffer[count - 1] = DEVPKEY_DeviceInterface_ReferenceString;
    }
    {
        struct property prop;
        DEVPROPTYPE type;
        DWORD len = 0;
        LSTATUS res;

        init_property( &prop, &DEVPKEY_Device_ContainerId, &type, NULL, &len, TRUE );
        res = query_device_interface_property( hkey, iface, &prop );
        if (!res || res == ERROR_MORE_DATA)
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else buffer[count - 1] = DEVPKEY_Device_ContainerId;
        }
    }
    swprintf( path, ARRAY_SIZE(path), L"%s\\Device Parameters", iface->refstr );
#endif
    for (UINT i = 0; i < ARRAY_SIZE(device_interface_properties); i++)
    {
        const struct property_desc *desc = device_interface_properties + i;
#ifdef __LIBERNT__
        if (desc->name && !RegGetValueW( hkey, path, desc->name, RRF_RT_ANY, NULL, NULL, NULL ))
#else
        if (desc->name && !RegQueryValueExW( hkey, desc->name, NULL, NULL, NULL, NULL ))
#endif
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else buffer[count - 1] = *desc->key;
        }
    }

    swprintf( path, ARRAY_SIZE(path), L"%s\\Properties", iface->refstr );
#ifdef __LIBERNT__
    if (!open_key( hkey, path, KEY_ENUMERATE_SUB_KEYS, TRUE, &props_key ))
    {
        WCHAR guid[39], pid[16], name[64];
        for (ULONG i = 0, len = ARRAY_SIZE(guid); !RegEnumKeyExW( props_key, i, guid, &len, NULL, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(guid))
        {
            HKEY guid_key;

            if (RegOpenKeyExW( props_key, guid, 0, KEY_ENUMERATE_SUB_KEYS, &guid_key )) continue;
            for (ULONG j = 0, pid_len = ARRAY_SIZE(pid); !RegEnumKeyExW( guid_key, j, pid, &pid_len, NULL, NULL, NULL, NULL ); j++, pid_len = ARRAY_SIZE(pid))
            {
                DEVPROPKEY key;
                UINT k;

                if (pid_len != 4) continue;
                swprintf( name, ARRAY_SIZE(name), L"%s\\%s", guid, pid );
                if (propkey_from_string( name, &key )) continue;
                if (!memcmp( &key, &DEVPKEY_DeviceInterface_Enabled, sizeof(key) ) ||
                    !memcmp( &key, &DEVPKEY_Device_InstanceId, sizeof(key) ) ||
                    !memcmp( &key, &DEVPKEY_DeviceInterface_ClassGuid, sizeof(key) ) ||
                    !memcmp( &key, &DEVPKEY_DeviceInterface_ReferenceString, sizeof(key) ) ||
                    !memcmp( &key, &DEVPKEY_Device_ContainerId, sizeof(key) )) continue;
                for (k = 0; k < ARRAY_SIZE(device_interface_properties); k++)
                    if (!memcmp( device_interface_properties[k].key, &key, sizeof(key) )) break;
                if (k < ARRAY_SIZE(device_interface_properties)) continue;
                if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
                else buffer[count - 1] = key;
            }
            RegCloseKey( guid_key );
        }
        RegCloseKey( props_key );
    }
#else
    if (!open_key( hkey, path, KEY_ENUMERATE_SUB_KEYS, TRUE, &props_key ))
    {
        WCHAR name[MAX_PATH];
        for (ULONG i = 0, len = ARRAY_SIZE(name); !RegEnumValueW( props_key, i, name, &len, 0, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(name))
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else err = propkey_from_string( name, buffer + count - 1 );
        }
        RegCloseKey( props_key );
    }
#endif

    *size = count;
    return err;
}

static LSTATUS get_device_interface_property_keys( const struct device_interface *iface, DEVPROPKEY *buffer, ULONG *size )
{
    LSTATUS err;
    HKEY hkey;

    if ((err = open_device_interface_key( iface, KEY_ALL_ACCESS, TRUE, &hkey ))) return err;
    err = enum_device_interface_property_keys( hkey, iface, buffer, size );
    RegCloseKey( hkey );

    return err;
}

struct device
{
    WCHAR enumerator[MAX_PATH];
    WCHAR device[MAX_PATH];
    WCHAR instance[MAX_PATH];
};

static LSTATUS init_device( struct device *dev, const WCHAR *name )
{
    WCHAR *tmp;

    dev->enumerator[0] = dev->device[0] = dev->instance[0] = 0;
    tmp = lstrcpynW( dev->enumerator, name, ARRAY_SIZE(dev->enumerator) );
    if (!(tmp = wcschr( dev->enumerator, '\\' ))) return ERROR_INVALID_DATA;

    *tmp++ = 0;
    wcscpy( dev->device, tmp );
    if ((tmp = wcschr( dev->device, '\\' ))) *tmp++ = 0;
    if (tmp) wcscpy( dev->instance, tmp );

    return ERROR_SUCCESS;
}

static LSTATUS open_device_key( HKEY root, const struct device *dev, REGSAM access, BOOL open, HKEY *hkey )
{
    WCHAR path[MAX_PATH];
    UINT len;

    len = swprintf( path, ARRAY_SIZE(path), L"%s", dev->enumerator );
    if (*dev->device) len += swprintf( path + len, ARRAY_SIZE(path) - len, L"\\%s", dev->device );
    if (*dev->instance) len += swprintf( path + len, ARRAY_SIZE(path) - len, L"\\%s", dev->instance );

    return open_enum_key( root, path, access, open, hkey );
}

static const struct property_desc device_properties[] =
{
    /* ansi-compatible CM_DRP properties */
    { &DEVPKEY_Device_DeviceDesc,                   DEVPROP_TYPE_STRING,                        L"DeviceDesc" },
    { &DEVPKEY_Device_HardwareIds,                  DEVPROP_TYPE_STRING_LIST,                   L"HardwareId" },
    { &DEVPKEY_Device_CompatibleIds,                DEVPROP_TYPE_STRING_LIST,                   L"CompatibleIDs" },
    { &DEVPKEY_Device_Service,                      DEVPROP_TYPE_STRING,                        L"Service" },
    { &DEVPKEY_Device_Class,                        DEVPROP_TYPE_STRING,                        L"Class" },
    { &DEVPKEY_Device_ClassGuid,                    DEVPROP_TYPE_GUID,                          L"ClassGuid" },
    { &DEVPKEY_Device_Driver,                       DEVPROP_TYPE_STRING,                        L"Driver" },
    { &DEVPKEY_Device_ConfigFlags,                  DEVPROP_TYPE_UINT32,                        L"ConfigFlags" },
    { &DEVPKEY_Device_Manufacturer,                 DEVPROP_TYPE_STRING,                        L"Mfg" },
    { &DEVPKEY_Device_FriendlyName,                 DEVPROP_TYPE_STRING,                        L"FriendlyName" },
    { &DEVPKEY_Device_LocationInfo,                 DEVPROP_TYPE_STRING,                        L"LocationInformation" },
    { &DEVPKEY_Device_PDOName,                      DEVPROP_TYPE_STRING,                        L"PDOName" },
    { &DEVPKEY_Device_Capabilities,                 DEVPROP_TYPE_UINT32,                        L"Capabilities" },
    { &DEVPKEY_Device_UINumber,                     DEVPROP_TYPE_UINT32,                        L"UINumber" },
    { &DEVPKEY_Device_UpperFilters,                 DEVPROP_TYPE_STRING_LIST,                   L"UpperFilters" },
    { &DEVPKEY_Device_LowerFilters,                 DEVPROP_TYPE_STRING_LIST,                   L"LowerFilters" },
    { &DEVPKEY_Device_BusTypeGuid,                  DEVPROP_TYPE_GUID,                          L"BusTypeGuid" },
    { &DEVPKEY_Device_LegacyBusType,                DEVPROP_TYPE_UINT32,                        L"LegacyBusType" },
    { &DEVPKEY_Device_BusNumber,                    DEVPROP_TYPE_UINT32,                        L"BusNumber" },
    { &DEVPKEY_Device_EnumeratorName,               DEVPROP_TYPE_STRING,                        L"EnumeratorName" },
    { &DEVPKEY_Device_Security,                     DEVPROP_TYPE_SECURITY_DESCRIPTOR,           L"Security" },
    { &DEVPKEY_Device_SecuritySDS,                  DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING,    L"SecuritySDS" },
    { &DEVPKEY_Device_DevType,                      DEVPROP_TYPE_UINT32,                        L"DevType" },
    { &DEVPKEY_Device_Exclusive,                    DEVPROP_TYPE_BOOLEAN,                       L"Exclusive" },
    { &DEVPKEY_Device_Characteristics,              DEVPROP_TYPE_UINT32,                        L"Characteristics" },
    { &DEVPKEY_Device_Address,                      DEVPROP_TYPE_UINT32,                        L"Address" },
    { &DEVPKEY_Device_UINumberDescFormat,           DEVPROP_TYPE_STRING,                        L"UINumberDescFormat" },
    { &DEVPKEY_Device_PowerData,                    DEVPROP_TYPE_BINARY,                        L"PowerData" },
    { &DEVPKEY_Device_RemovalPolicy,                DEVPROP_TYPE_UINT32,                        L"RemovalPolicy" },
    { &DEVPKEY_Device_RemovalPolicyDefault,         DEVPROP_TYPE_UINT32,                        L"RemovalPolicyDefault" },
    { &DEVPKEY_Device_RemovalPolicyOverride,        DEVPROP_TYPE_UINT32,                        L"RemovalPolicyOverride" },
    { &DEVPKEY_Device_InstallState,                 DEVPROP_TYPE_UINT32,                        L"InstallState" },
    /* TODO: Build location paths from the bus location interfaces. */
    { &DEVPKEY_Device_LocationPaths,                DEVPROP_TYPE_STRING_LIST,                   L"LocationPaths" },
    { &DEVPKEY_Device_BaseContainerId,              DEVPROP_TYPE_GUID,                          L"BaseContainerId" },
    /* unicode-only properties */
#ifdef __LIBERNT__
    { &DEVPKEY_NAME,                                DEVPROP_TYPE_STRING },
#endif
    { &DEVPKEY_Device_InstanceId,                   DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_DevNodeStatus,                DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_ProblemCode,                  DEVPROP_TYPE_UINT32 },
    /* TODO: Publish the device IDs from EjectionRelations. */
    { &DEVPKEY_Device_EjectionRelations,            DEVPROP_TYPE_STRING_LIST },
    /* TODO: Publish the device IDs from RemovalRelations. */
    { &DEVPKEY_Device_RemovalRelations,             DEVPROP_TYPE_STRING_LIST },
    /* TODO: Publish the device IDs from PowerRelations. */
    { &DEVPKEY_Device_PowerRelations,               DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_BusRelations,                 DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_Parent,                       DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_Children,                     DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_Siblings,                     DEVPROP_TYPE_STRING_LIST },
    /* TODO: Publish the device IDs from TransportRelations. */
    { &DEVPKEY_Device_TransportRelations,           DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_ProblemStatus,                DEVPROP_TYPE_NTSTATUS },
    { &DEVPKEY_Device_Reported,                     DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_Legacy,                       DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_ContainerId,                  DEVPROP_TYPE_GUID,                          L"ContainerId" },
    { &DEVPKEY_Device_InLocalMachineContainer,      DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_Model,                        DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_ModelId,                      DEVPROP_TYPE_GUID },
    { &DEVPKEY_Device_FriendlyNameAttributes,       DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_ManufacturerAttributes,       DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_PresenceNotForDevice,         DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_SignalStrength,               DEVPROP_TYPE_INT32 },
    { &DEVPKEY_Device_IsAssociateableByUserAction,  DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_ShowInUninstallUI,            DEVPROP_TYPE_BOOLEAN },
    /* TODO: Publish the firmware proximity domain for the device. */
    { &DEVPKEY_Device_Numa_Proximity_Domain,        DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_DHP_Rebalance_Policy,         DEVPROP_TYPE_UINT32 },
    /* TODO: Populate the devnode index from the firmware domain and node map. */
    { &DEVPKEY_Device_Numa_Node,                    DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_BusReportedDeviceDesc,        DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_IsPresent,                    DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_HasProblem,                   DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_ConfigurationId,              DEVPROP_TYPE_STRING },
    /* TODO: Establish how Windows hashes the IDs reported by the bus. */
    { &DEVPKEY_Device_ReportedDeviceIdsHash,        DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_PhysicalDeviceLocation,       DEVPROP_TYPE_BINARY },
    /* TODO: Publish the ACPI namespace path for devices with a firmware node. */
    { &DEVPKEY_Device_BiosDeviceName,               DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_DriverProblemDesc,            DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_DebuggerSafe,                 DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_PostInstallInProgress,        DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_Stack,                        DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_ExtendedConfigurationIds,     DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_IsRebootRequired,             DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_FirmwareDate,                 DEVPROP_TYPE_FILETIME },
    { &DEVPKEY_Device_FirmwareVersion,              DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_FirmwareRevision,             DEVPROP_TYPE_STRING },
    { &DEVPKEY_Device_DependencyProviders,          DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_DependencyDependents,         DEVPROP_TYPE_STRING_LIST },
    { &DEVPKEY_Device_SoftRestartSupported,         DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_ExtendedAddress,              DEVPROP_TYPE_UINT64 },
    { &DEVPKEY_Device_SessionId,                    DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_InstallDate,                  DEVPROP_TYPE_FILETIME },
    { &DEVPKEY_Device_FirstInstallDate,             DEVPROP_TYPE_FILETIME },
    { &DEVPKEY_Device_LastArrivalDate,              DEVPROP_TYPE_FILETIME },
    /* TODO: Record the time when a device leaves the tree. */
    { &DEVPKEY_Device_LastRemovalDate,              DEVPROP_TYPE_FILETIME },
    { &DEVPKEY_Device_DriverDate,                   DEVPROP_TYPE_FILETIME,                      L"DriverDateData" },
    { &DEVPKEY_Device_DriverVersion,                DEVPROP_TYPE_STRING,                        L"DriverVersion" },
    { &DEVPKEY_Device_DriverDesc,                   DEVPROP_TYPE_STRING,                        L"DriverDesc" },
    { &DEVPKEY_Device_DriverInfPath,                DEVPROP_TYPE_STRING,                        L"InfPath" },
    { &DEVPKEY_Device_DriverInfSection,             DEVPROP_TYPE_STRING,                        L"InfSection" },
    { &DEVPKEY_Device_DriverInfSectionExt,          DEVPROP_TYPE_STRING,                        L"InfSectionExt" },
    { &DEVPKEY_Device_MatchingDeviceId,             DEVPROP_TYPE_STRING,                        L"MatchingDeviceId" },
    { &DEVPKEY_Device_DriverProvider,               DEVPROP_TYPE_STRING,                        L"ProviderName" },
    { &DEVPKEY_Device_DriverPropPageProvider,       DEVPROP_TYPE_STRING,                        L"EnumPropPages32" },
    { &DEVPKEY_Device_DriverCoInstallers,           DEVPROP_TYPE_STRING_LIST,                   L"CoInstallers32" },
    { &DEVPKEY_Device_ResourcePickerTags,           DEVPROP_TYPE_STRING,                        L"ResourcePickerTags" },
    { &DEVPKEY_Device_ResourcePickerExceptions,     DEVPROP_TYPE_STRING,                        L"ResourcePickerExceptions" },
    { &DEVPKEY_Device_DriverRank,                   DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_DriverLogoLevel,              DEVPROP_TYPE_UINT32 },
    { &DEVPKEY_Device_NoConnectSound,               DEVPROP_TYPE_BOOLEAN },
    /* TODO: Record when driver selection chose a generic driver. */
    { &DEVPKEY_Device_GenericDriverInstalled,       DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_AdditionalSoftwareRequested,  DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_SafeRemovalRequired,          DEVPROP_TYPE_BOOLEAN },
    { &DEVPKEY_Device_SafeRemovalRequiredOverride,  DEVPROP_TYPE_BOOLEAN },
};

#ifdef __LIBERNT__
static DEVINST device_get_devnode( const struct device *dev )
{
    WCHAR instance_id[3 * MAX_PATH];
    UINT len;

    len = swprintf( instance_id, ARRAY_SIZE(instance_id), L"%s", dev->enumerator );
    if (*dev->device)
        len += swprintf( instance_id + len, ARRAY_SIZE(instance_id) - len, L"\\%s", dev->device );
    if (*dev->instance)
        swprintf( instance_id + len, ARRAY_SIZE(instance_id) - len, L"\\%s", dev->instance );

    return CfgmgrDevInstFromId( instance_id );
}

static LSTATUS query_kernel_device_property( const struct device *dev, ULONG property, DEVPROPTYPE type, struct property *prop )
{
    BYTE stack_buffer[512], *data = stack_buffer;
    ULONG size = sizeof(stack_buffer), reg_type = REG_NONE;
    LSTATUS err = ERROR_NOT_FOUND;
    const void *value;
    CONFIGRET ret;
    DEVINST node;
    GUID guid;

    if (!(node = device_get_devnode( dev ))) return ERROR_NOT_FOUND;

    ret = CfgmgrGetDevNodeRegistryPropertyW( node, property, &reg_type, data, &size, 0, NULL );
    if (ret == CR_BUFFER_SMALL)
    {
        if (!(data = malloc( size ))) return ERROR_OUTOFMEMORY;
        ret = CfgmgrGetDevNodeRegistryPropertyW( node, property, &reg_type, data, &size, 0, NULL );
    }

    if (ret == CR_SUCCESS)
    {
        value = data;
        if (type == DEVPROP_TYPE_GUID && reg_type == REG_SZ)
        {
            if (guid_from_string( (const WCHAR *)data, &guid )) size = 0;
            else
            {
                value = &guid;
                size = sizeof(guid);
            }
        }

        if (size)
        {
            err = *prop->size >= size ? ERROR_SUCCESS : ERROR_MORE_DATA;
            if (!err && prop->buffer) memcpy( prop->buffer, value, size );
            *prop->size = size;
            if (prop->type) *prop->type = type;
            if (prop->reg_type) *prop->reg_type = reg_type;
        }
    }

    if (data != stack_buffer) free( data );
    return err;
}

static LSTATUS append_devnode_id( DEVINST node, WCHAR **list, UINT *len )
{
    WCHAR id[MAX_DEVICE_ID_LEN], *tmp;
    UINT id_len;

    if (!CfgmgrIdFromDevInst( node, id, ARRAY_SIZE(id) )) return ERROR_SUCCESS;
    id_len = wcslen( id ) + 1;
    if (!(tmp = realloc( *list, (*len + id_len + 1) * sizeof(WCHAR) ))) return ERROR_OUTOFMEMORY;
    memcpy( tmp + *len, id, id_len * sizeof(WCHAR) );
    *len += id_len;
    tmp[*len] = 0;
    *list = tmp;
    return ERROR_SUCCESS;
}

static LSTATUS query_device_relations( const struct device *dev, BOOL siblings, struct property *prop )
{
    DEVINST node, parent, child, next;
    WCHAR *list = NULL;
    LSTATUS err = ERROR_SUCCESS;
    UINT len = 0;

    if (!(node = device_get_devnode( dev ))) return ERROR_NOT_FOUND;
    parent = node;
    if (siblings && CM_Get_Parent( &parent, node, 0 )) return ERROR_NOT_FOUND;

    if (!CM_Get_Child( &child, parent, 0 ))
    {
        do
        {
            if (child != node && (err = append_devnode_id( child, &list, &len ))) break;
            next = 0;
        } while (!CM_Get_Sibling( &next, child, 0 ) && (child = next));
    }

    if (!err && !list) err = ERROR_NOT_FOUND;
    if (!err) err = return_property( prop, DEVPROP_TYPE_STRING_LIST, list, (len + 1) * sizeof(WCHAR) );
    free( list );
    return err;
}

static LSTATUS query_device_parent( const struct device *dev, struct property *prop )
{
    WCHAR id[MAX_DEVICE_ID_LEN];
    DEVINST node, parent;

    if (!(node = device_get_devnode( dev ))) return ERROR_NOT_FOUND;
    if (CM_Get_Parent( &parent, node, 0 )) return ERROR_NOT_FOUND;
    if (!CfgmgrIdFromDevInst( parent, id, ARRAY_SIZE(id) )) return ERROR_NOT_FOUND;
    return return_property_string( prop, id );
}

static LSTATUS query_device_status( const struct device *dev, BOOL problem_code, struct property *prop )
{
    ULONG status, problem;
    DEVINST node;

    if (!(node = device_get_devnode( dev ))) return ERROR_NOT_FOUND;
    if (CM_Get_DevNode_Status( &status, &problem, node, 0 )) return ERROR_NOT_FOUND;
    return return_property( prop, DEVPROP_TYPE_UINT32, problem_code ? &problem : &status, sizeof(ULONG) );
}

static LSTATUS query_driver_property( HKEY hkey, const struct property_desc *desc, struct property *prop )
{
    WCHAR driver[MAX_PATH];
    HKEY driver_key;
    LSTATUS err;

    if (query_value( hkey, L"Driver", driver, ARRAY_SIZE(driver) )) return ERROR_NOT_FOUND;
    if (open_class_key( HKEY_LOCAL_MACHINE, driver, KEY_QUERY_VALUE, TRUE, &driver_key )) return ERROR_NOT_FOUND;
    err = query_named_property( driver_key, desc->name, desc->type, prop );
    RegCloseKey( driver_key );
    return err;
}
#endif

#ifdef __LIBERNT__
/* Windows keeps no class name in an instance key: it is the Class value of the class key ClassGUID names */
static LSTATUS query_device_class_name( HKEY hkey, struct property *prop )
{
    WCHAR guid[40], path[ARRAY_SIZE(L"System\\CurrentControlSet\\Control\\Class\\") + ARRAY_SIZE(guid)];
    DWORD size = sizeof(guid), type;
    LSTATUS err;
    HKEY class_key;

    if (RegQueryValueExW( hkey, L"ClassGUID", NULL, &type, (BYTE *)guid, &size ) || type != REG_SZ || size < 2 * sizeof(WCHAR))
        return ERROR_NOT_FOUND;
    guid[min( size / sizeof(WCHAR), ARRAY_SIZE(guid) - 1 )] = 0;
    swprintf( path, ARRAY_SIZE(path), L"System\\CurrentControlSet\\Control\\Class\\%s", guid );
    if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &class_key )) return ERROR_NOT_FOUND;
    err = query_named_property( class_key, L"Class", DEVPROP_TYPE_STRING, prop );
    RegCloseKey( class_key );
    return err;
}
#endif

static LSTATUS query_device_property( HKEY hkey, const struct device *dev, struct property *prop )
{
#ifdef __LIBERNT__
    if (!memcmp( &DEVPKEY_Device_InLocalMachineContainer, &prop->key, sizeof(prop->key) ))
        return CfgmgrQueryMachineContainer( device_get_devnode( dev ), prop );
    if (CmApiIsLiveProperty( &prop->key ))
        return CfgmgrQueryDeviceProperty( device_get_devnode( dev ), prop );
    if (!memcmp( &DEVPKEY_Device_SecuritySDS, &prop->key, sizeof(prop->key) ))
        return query_class_security_string( hkey, prop );
    if (!memcmp( &DEVPKEY_Device_Class, &prop->key, sizeof(prop->key) ))
        return query_device_class_name( hkey, prop );
    if (!memcmp( &DEVPKEY_Device_Parent, &prop->key, sizeof(prop->key) ))
        return query_device_parent( dev, prop );
    if (!memcmp( &DEVPKEY_Device_Children, &prop->key, sizeof(prop->key) ) ||
        !memcmp( &DEVPKEY_Device_BusRelations, &prop->key, sizeof(prop->key) ))
        return query_device_relations( dev, FALSE, prop );
    if (!memcmp( &DEVPKEY_Device_Siblings, &prop->key, sizeof(prop->key) ))
        return query_device_relations( dev, TRUE, prop );
    if (!memcmp( &DEVPKEY_Device_DevNodeStatus, &prop->key, sizeof(prop->key) ))
        return query_device_status( dev, FALSE, prop );
    if (!memcmp( &DEVPKEY_Device_ProblemCode, &prop->key, sizeof(prop->key) ))
        return query_device_status( dev, TRUE, prop );
#endif
    if (!memcmp( &DEVPKEY_Device_InstanceId, &prop->key, sizeof(prop->key) ))
    {
        WCHAR instance_id[3 * MAX_PATH];
        UINT len;

        /* The property names the complete devnode, not just the last
         * component of its Enum registry path. */
        len = swprintf( instance_id, ARRAY_SIZE(instance_id), L"%s", dev->enumerator );
        if (*dev->device)
            len += swprintf( instance_id + len, ARRAY_SIZE(instance_id) - len, L"\\%s", dev->device );
        if (*dev->instance)
            swprintf( instance_id + len, ARRAY_SIZE(instance_id) - len, L"\\%s", dev->instance );
#ifdef __LIBERNT__
        wcsupr( instance_id );
#endif
        return return_property_string( prop, instance_id );
    }
#ifdef __LIBERNT__
    if (!memcmp( &DEVPKEY_NAME, &prop->key, sizeof(prop->key) ))
    {
        LSTATUS err = query_named_property( hkey, L"FriendlyName", DEVPROP_TYPE_STRING, prop );
        if (err == ERROR_NOT_FOUND) err = query_named_property( hkey, L"DeviceDesc", DEVPROP_TYPE_STRING, prop );
        return err;
    }
#endif

    for (UINT i = 0; i < ARRAY_SIZE(device_properties); i++)
    {
        const struct property_desc *desc = device_properties + i;
        if (memcmp( desc->key, &prop->key, sizeof(prop->key) )) continue;
#ifdef __LIBERNT__
        if (!memcmp( &DEVPKEY_Device_DeviceDesc, &prop->key, sizeof(prop->key.fmtid) ) &&
            CfgmgrIsKernelDevNodeProperty( prop->key.pid - 1 ))
            return query_kernel_device_property( dev, prop->key.pid - 1, desc->type, prop );
        if (desc->name && !memcmp( &DEVPKEY_Device_DriverDate, &prop->key, sizeof(prop->key.fmtid) ))
            return query_driver_property( hkey, desc, prop );
#endif
        if (!desc->name) return query_property( hkey, L"Properties\\", desc->type, prop );
        return query_named_property( hkey, desc->name, desc->type, prop );
    }

    if (!memcmp( &DEVPKEY_Device_DeviceDesc, &prop->key, sizeof(prop->key.fmtid) ))
    {
        FIXME( "property %#lx not implemented\n", prop->key.pid - 1 );
        return ERROR_UNKNOWN_PROPERTY;
    }

    return query_property( hkey, L"Properties\\", DEVPROP_TYPE_EMPTY, prop );
}

static LSTATUS get_device_property( HKEY root, const struct device *dev, struct property *prop )
{
    LSTATUS err;
    HKEY hkey;

    if (!(err = open_device_key( root, dev, KEY_QUERY_VALUE, TRUE, &hkey )))
    {
        err = query_device_property( hkey, dev, prop );
        RegCloseKey( hkey );
    }

    if (err && err != ERROR_MORE_DATA) *prop->size = 0;
    return err;
}

#ifdef __LIBERNT__
static LSTATUS query_device_container_id( const WCHAR *instance_id, struct property *prop )
{
    struct device dev;

    if (init_device( &dev, instance_id )) return ERROR_NOT_FOUND;
    return get_device_property( HKEY_LOCAL_MACHINE, &dev, prop );
}

#endif
LSTATUS enum_device_property_keys( HKEY hkey, const struct device *dev, DEVPROPKEY *buffer, ULONG *size )
{
    ULONG capacity = *size, count = 0;
    LSTATUS err = ERROR_SUCCESS;
    HKEY props_key;

#ifdef __LIBERNT__
    for (UINT i = 0; i < ARRAY_SIZE(device_properties); i++)
    {
        const struct property_desc *desc = device_properties + i;
        struct property prop;
        DEVPROPTYPE type;
        DWORD len = 0;
        LSTATUS res;

        init_property( &prop, desc->key, &type, NULL, &len, TRUE );
        res = query_device_property( hkey, dev, &prop );
        if (res && res != ERROR_MORE_DATA) continue;
        if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
        else buffer[count - 1] = *desc->key;
    }
#else
    if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
    else buffer[count - 1] = DEVPKEY_Device_InstanceId;

    for (UINT i = 0; i < ARRAY_SIZE(device_properties); i++)
    {
        const struct property_desc *desc = device_properties + i;
        if (desc->name && !RegQueryValueExW( hkey, desc->name, NULL, NULL, NULL, NULL ))
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else buffer[count - 1] = *desc->key;
        }
    }
#endif

#ifdef __LIBERNT__
    if (!open_key( hkey, L"Properties", KEY_ENUMERATE_SUB_KEYS, TRUE, &props_key ))
    {
        WCHAR guid[39], pid[16], name[64];
        for (ULONG i = 0, len = ARRAY_SIZE(guid); !RegEnumKeyExW( props_key, i, guid, &len, NULL, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(guid))
        {
            HKEY guid_key;

            if (RegOpenKeyExW( props_key, guid, 0, KEY_ENUMERATE_SUB_KEYS, &guid_key )) continue;
            for (ULONG j = 0, pid_len = ARRAY_SIZE(pid); !RegEnumKeyExW( guid_key, j, pid, &pid_len, NULL, NULL, NULL, NULL ); j++, pid_len = ARRAY_SIZE(pid))
            {
                DEVPROPKEY key;
                UINT k;

                if (pid_len != 4) continue;
                swprintf( name, ARRAY_SIZE(name), L"%s\\%s", guid, pid );
                if (propkey_from_string( name, &key )) continue;
                for (k = 0; k < ARRAY_SIZE(device_properties); k++)
                    if (!memcmp( device_properties[k].key, &key, sizeof(key) )) break;
                if (k < ARRAY_SIZE(device_properties)) continue;
                if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
                else buffer[count - 1] = key;
            }
            RegCloseKey( guid_key );
        }
        RegCloseKey( props_key );
    }
#else
    if (!open_key( hkey, L"Properties", KEY_ENUMERATE_SUB_KEYS, TRUE, &props_key ))
    {
        WCHAR name[MAX_PATH];
        for (ULONG i = 0, len = ARRAY_SIZE(name); !RegEnumValueW( props_key, i, name, &len, 0, NULL, NULL, NULL ); i++, len = ARRAY_SIZE(name))
        {
            if (capacity < ++count || !buffer) err = ERROR_MORE_DATA;
            else err = propkey_from_string( name, buffer + count - 1 );
        }
        RegCloseKey( props_key );
    }
#endif

    *size = count;
    return err;
}

static LSTATUS get_device_property_keys( HKEY root, const struct device *dev, DEVPROPKEY *buffer, ULONG *size )
{
    LSTATUS err;
    HKEY hkey;

    if ((err = open_device_key( root, dev, KEY_QUERY_VALUE, TRUE, &hkey ))) return err;
    err = enum_device_property_keys( hkey, dev, buffer, size );
    RegCloseKey( hkey );

    return err;
}

static LSTATUS get_device_strings( const WCHAR *instance_id, const DEVPROPKEY *key, ULONG *size, WCHAR *buffer )
{
#ifdef __LIBERNT__
    const WCHAR *instance = instance_id;
#else
    const WCHAR *instance = instance_id && *instance_id ? instance_id : L"HTREE\\ROOT\\0";
#endif
    struct property prop;
    struct device dev;
    DEVPROPTYPE type;
    LSTATUS err;

#ifdef __LIBERNT__
    if (!instance || !*instance || init_device( &dev, instance )) return ERROR_NOT_FOUND;
#else
    if ((err = init_device( &dev, instance ))) return err;
#endif
    if ((err = init_property( &prop, key, &type, buffer, size, TRUE ))) return err;

    if (!(err = get_device_property( HKEY_LOCAL_MACHINE, &dev, &prop ))) *size *= 3; /* maximum ANSI conversion size */
    return err;
}

static LSTATUS matches_device_property( HKEY hkey, struct device *dev, const DEVPROPKEY *key, const WCHAR *value )
{
    WCHAR buffer[MAX_PATH];
    ULONG size = sizeof(buffer);
    struct property prop;
    DEVPROPTYPE type;
    LSTATUS err;

    if (!key) return ERROR_SUCCESS;
    if ((err = init_property( &prop, key, &type, (BYTE *)buffer, &size, FALSE ))) return err;
#ifdef __LIBERNT__
    if ((err = query_device_property( hkey, dev, &prop ))) return (err == ERROR_FILE_NOT_FOUND || err == ERROR_NOT_FOUND) ? ERROR_NO_MATCH : err;
#else
    if ((err = query_device_property( hkey, dev, &prop ))) return err == ERROR_FILE_NOT_FOUND ? ERROR_NO_MATCH : err;
#endif
    return wcsicmp( buffer, value ) ? ERROR_NO_MATCH : ERROR_SUCCESS;
}

#ifdef __LIBERNT__
/* ERROR_NO_MATCH when neither filter list of the key names the service */
static LSTATUS matches_filters( HKEY hkey, const WCHAR *service )
{
    static const WCHAR *const values[] = { L"UpperFilters", L"LowerFilters" };

    for (UINT i = 0; i < ARRAY_SIZE(values); i++)
    {
        WCHAR *list = NULL, *name;
        DWORD size = 0;
        LSTATUS err;

        while ((!(err = RegGetValueW( hkey, NULL, values[i], RRF_RT_REG_MULTI_SZ, NULL, list, &size )) && !list) || err == ERROR_MORE_DATA)
        {
            free( list );
            if (!(list = calloc( 1, size + 2 * sizeof(WCHAR) ))) return ERROR_OUTOFMEMORY;
        }

        if (!err && list)
        {
            for (name = list; *name; name += wcslen( name ) + 1)
            {
                if (wcsicmp( name, service )) continue;
                free( list );
                return ERROR_SUCCESS;
            }
        }
        free( list );
    }

    return ERROR_NO_MATCH;
}

/* a device belongs to its function driver and to every filter driver registered for it or for its class */
static LSTATUS matches_device_service( HKEY hkey, struct device *dev, const WCHAR *service )
{
    WCHAR guid[39];
    DWORD size = sizeof(guid);
    HKEY root, class_key;
    LSTATUS err;

    if ((err = matches_device_property( hkey, dev, &DEVPKEY_Device_Service, service )) != ERROR_NO_MATCH) return err;
    if ((err = matches_filters( hkey, service )) != ERROR_NO_MATCH) return err;
    if (RegGetValueW( hkey, NULL, L"ClassGUID", RRF_RT_REG_SZ, NULL, guid, &size )) return ERROR_NO_MATCH;

    root = cache_root_key( HKEY_LOCAL_MACHINE, control_classW, NULL );
    if (root == (HKEY)-1 || open_key( root, guid, KEY_QUERY_VALUE, TRUE, &class_key )) return ERROR_NO_MATCH;
    err = matches_filters( class_key, service );
    RegCloseKey( class_key );
    return err;
}
#endif

static LSTATUS enum_device_instances( HKEY root, struct device *dev, const DEVPROPKEY *key, const WCHAR *value,
                                      BOOL all, enum_objects_cb callback, void *context )
{
    LSTATUS err = ERROR_SUCCESS;
    HKEY hkey;
    UINT len;

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, dev->instance, ARRAY_SIZE(dev->instance) )); i++)
    {
        if ((err = open_key( root, dev->instance, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, TRUE, &hkey ))) break;
#ifdef __LIBERNT__
        err = key == &DEVPKEY_Device_Service ? matches_device_service( hkey, dev, value ) : matches_device_property( hkey, dev, key, value );
        if (err == ERROR_NO_MATCH) err = ERROR_SUCCESS;
#else
        if ((err = matches_device_property( hkey, dev, key, value )) == ERROR_NO_MATCH) err = ERROR_SUCCESS;
#endif
        else if (!err)
        {
            WCHAR path[MAX_PATH];
            len = swprintf( path, ARRAY_SIZE(path), L"%s\\%s\\%s", dev->enumerator, dev->device, dev->instance );
#ifdef __LIBERNT__
            if (all || CfgmgrIsDevicePresent( path ))
#endif
            err = callback( hkey, dev, path, len + 1, context );
        }
        RegCloseKey( hkey );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;

    return err;
}

static LSTATUS enum_enumerator_devices( HKEY root, struct device *dev, const WCHAR *device, const DEVPROPKEY *key,
                                        const WCHAR *prop, BOOL all, enum_objects_cb callback, void *context )
{
    LSTATUS err = ERROR_SUCCESS;
    HKEY hkey;

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, dev->device, ARRAY_SIZE(dev->device) )); i++)
    {
        if (device && wcsicmp( dev->device, device )) continue;
        if ((err = open_key( root, dev->device, KEY_ENUMERATE_SUB_KEYS, TRUE, &hkey ))) break;
        err = enum_device_instances( hkey, dev, key, prop, all, callback, context );
        RegCloseKey( hkey );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;

    return err;
}

static LSTATUS enum_devices( const WCHAR *filter, const DEVPROPKEY *key, const WCHAR *value, BOOL all, enum_objects_cb callback, void *context )
{
    WCHAR enumerator[MAX_PATH], *device = NULL;
    LSTATUS err = ERROR_SUCCESS;
    struct device dev;
    HKEY root, hkey;

    if (key && !value) return ERROR_INVALID_USER_BUFFER;
    if (filter)
    {
        if (!*filter) return ERROR_NO_MORE_ITEMS;
        lstrcpynW( enumerator, filter, ARRAY_SIZE(enumerator) );
        if ((device = wcschr( enumerator, '\\' ))) *device++ = 0;
        if (device && wcschr( device, '\\' )) return ERROR_NO_MORE_ITEMS;
    }

    root = cache_root_key( HKEY_LOCAL_MACHINE, enum_rootW, NULL );
    if (root == (HKEY)-1) return ERROR_FILE_NOT_FOUND;

    for (UINT i = 0; !err && !(err = RegEnumKeyW( root, i, dev.enumerator, ARRAY_SIZE(dev.enumerator) )); i++)
    {
        if (filter && wcsicmp( dev.enumerator, enumerator )) continue;
        if ((err = open_key( root, dev.enumerator, KEY_ENUMERATE_SUB_KEYS, TRUE, &hkey ))) break;
        err = enum_enumerator_devices( hkey, &dev, device, key, value, all, callback, context );
        RegCloseKey( hkey );
    }
    if (err == ERROR_NO_MORE_ITEMS) err = ERROR_SUCCESS;

    if (!err) callback( NULL, NULL, L"", 1, context );
    return err;
}

static CRITICAL_SECTION devnode_cs;
static CRITICAL_SECTION_DEBUG devnode_cs_debug = {
    0, 0, &devnode_cs,
    { &devnode_cs_debug.ProcessLocksList,
      &devnode_cs_debug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": devnode_cs") }
};
static CRITICAL_SECTION devnode_cs = { &devnode_cs_debug, -1, 0, 0, 0, 0 };

/* tree of the devnodes which have been accessed */
static struct device *devnodes;
static UINT devnodes_count, devnodes_capacity;

/* devnode_cs must be held */
static DEVINST devnodes_lookup( const struct device *dev )
{
    for (DEVINST i = 0; i < devnodes_count; ++i)
    {
        if (wcsicmp( devnodes[i].enumerator, dev->enumerator )) continue;
        if (wcsicmp( devnodes[i].device, dev->device )) continue;
        if (!wcsicmp( devnodes[i].instance, dev->instance )) return i + 1;
    }

    return 0;
}

/* devnode_cs must be held */
static LSTATUS devnodes_append( const struct device *dev, DEVINST *node )
{
    if (devnodes_count == devnodes_capacity)
    {
        UINT capacity = max( 256, devnodes_capacity * 3 / 2 );
        struct device *tmp;

        if (capacity <= devnodes_capacity || !(tmp = realloc( devnodes, capacity * sizeof(*devnodes) ))) return ERROR_OUTOFMEMORY;
        memset( tmp + devnodes_capacity, 0, (capacity - devnodes_capacity) * sizeof(*devnodes) );
        devnodes_capacity = capacity;
        devnodes = tmp;
    }

    devnodes[devnodes_count] = *dev;
    *node = ++devnodes_count; /* index 0 is reserved */

    return ERROR_SUCCESS;
}

static LSTATUS devnode_get_device( DEVINST node, struct device *dev )
{
    LSTATUS err = ERROR_SUCCESS;

    EnterCriticalSection( &devnode_cs );
    if (!node || node > devnodes_count) err = ERROR_NO_SUCH_DEVICE;
    else *dev = devnodes[node - 1];
    LeaveCriticalSection( &devnode_cs );

    return err;
}

#ifdef __LIBERNT__
DEVINST CfgmgrDevInstFromId( const WCHAR *id )
{
    struct device dev;
    DEVINST node;

    if (!id || init_device( &dev, id )) return 0;

    EnterCriticalSection( &devnode_cs );
    if (!(node = devnodes_lookup( &dev )) && devnodes_append( &dev, &node )) node = 0;
    LeaveCriticalSection( &devnode_cs );

    return node;
}

BOOL CfgmgrIdFromDevInst( DEVINST node, WCHAR *id, ULONG len )
{
    struct device dev;
    UINT path_len;

    if (devnode_get_device( node, &dev )) return FALSE;

    path_len = swprintf( id, len, L"%s", dev.enumerator );
    if (*dev.device) path_len += swprintf( id + path_len, len - path_len, L"\\%s", dev.device );
    if (*dev.instance) swprintf( id + path_len, len - path_len, L"\\%s", dev.instance );

    return TRUE;
}

#endif
static CONFIGRET map_error( LSTATUS err )
{
    switch (err)
    {
    case ERROR_INVALID_PARAMETER:                 return CR_FAILURE;
    case ERROR_INVALID_USER_BUFFER:               return CR_INVALID_POINTER;
    case ERROR_FILE_NOT_FOUND:                    return CR_NO_SUCH_REGISTRY_KEY;
    case ERROR_MORE_DATA:                         return CR_BUFFER_SMALL;
    case ERROR_NO_MORE_ITEMS:                     return CR_NO_SUCH_VALUE;
    case ERROR_NOT_FOUND:                         return CR_NO_SUCH_VALUE;
    case ERROR_SUCCESS:                           return CR_SUCCESS;
    case ERROR_UNKNOWN_PROPERTY:                  return CR_INVALID_PROPERTY;
    default: WARN( "unmapped error %lu\n", err ); return CR_FAILURE;
    }
}

#ifndef __LIBERNT__
static CONFIGRET map_error_node( LSTATUS err )
{
    switch (err)
    {
    case ERROR_INVALID_DATA: return CR_INVALID_DEVNODE;
    case ERROR_NOT_FOUND: return CR_NO_SUCH_DEVNODE;
    case ERROR_FILE_NOT_FOUND: return CR_NO_SUCH_DEVNODE;
    default: return map_error( err );
    }
}
#endif

/***********************************************************************
 *           CM_MapCrToWin32Err (cfgmgr32.@)
 */
DWORD WINAPI CM_MapCrToWin32Err( CONFIGRET code, DWORD default_error )
{
    TRACE( "code: %#lx, default_error: %ld\n", code, default_error );

    switch (code)
    {
    case CR_SUCCESS:                  return ERROR_SUCCESS;
    case CR_OUT_OF_MEMORY:            return ERROR_NOT_ENOUGH_MEMORY;
    case CR_INVALID_POINTER:          return ERROR_INVALID_USER_BUFFER;
    case CR_INVALID_FLAG:             return ERROR_INVALID_FLAGS;
    case CR_INVALID_DEVNODE:
    case CR_INVALID_DEVICE_ID:
    case CR_INVALID_MACHINENAME:
    case CR_INVALID_PROPERTY:
    case CR_INVALID_REFERENCE_STRING: return ERROR_INVALID_DATA;
    case CR_NO_SUCH_DEVNODE:
    case CR_NO_SUCH_VALUE:
    case CR_NO_SUCH_DEVICE_INTERFACE: return ERROR_NOT_FOUND;
    case CR_ALREADY_SUCH_DEVNODE:     return ERROR_ALREADY_EXISTS;
    case CR_BUFFER_SMALL:             return ERROR_INSUFFICIENT_BUFFER;
    case CR_NO_REGISTRY_HANDLE:       return ERROR_INVALID_HANDLE;
    case CR_REGISTRY_ERROR:           return ERROR_REGISTRY_CORRUPT;
    case CR_NO_SUCH_REGISTRY_KEY:     return ERROR_FILE_NOT_FOUND;
    case CR_REMOTE_COMM_FAILURE:
    case CR_MACHINE_UNAVAILABLE:
    case CR_NO_CM_SERVICES:           return ERROR_SERVICE_NOT_ACTIVE;
    case CR_ACCESS_DENIED:            return ERROR_ACCESS_DENIED;
    case CR_CALL_NOT_IMPLEMENTED:     return ERROR_CALL_NOT_IMPLEMENTED;
    }

    return default_error;
}

#ifndef __LIBERNT__
/***********************************************************************
 *      CM_Connect_MachineW  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Connect_MachineW( const WCHAR *name, HMACHINE *machine )
{
    FIXME( "name %s, machine %p stub!\n", debugstr_w(name), machine );
    return CR_ACCESS_DENIED;
}

/***********************************************************************
 *              CM_Connect_MachineA  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Connect_MachineA( const char *name, HMACHINE *machine )
{
    FIXME( "name %s, machine %p stub!\n", debugstr_a(name), machine );
    return CR_ACCESS_DENIED;
}

/***********************************************************************
 *      CM_Disconnect_Machine  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Disconnect_Machine( HMACHINE machine )
{
    FIXME( "machine %p stub!\n", machine );
    return CR_SUCCESS;
}
#endif

/***********************************************************************
 *           CM_Enumerate_Classes_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_Classes_Ex( ULONG index, GUID *class, ULONG flags, HMACHINE machine )
{
    WCHAR buffer[39];
    LSTATUS err;
    HKEY root;

    TRACE( "index %lu, class %s, flags %#lx, machine %p\n", index, debugstr_guid(class), flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!class) return CR_INVALID_POINTER;
    if (flags & ~CM_ENUMERATE_CLASSES_BITS) return CR_INVALID_FLAG;

    if (flags == CM_ENUMERATE_CLASSES_INSTALLER) root = cache_root_key( HKEY_LOCAL_MACHINE, control_classW, NULL );
    else root = cache_root_key( HKEY_LOCAL_MACHINE, device_classesW, NULL );
    if (root == (HKEY)-1) return CR_NO_SUCH_REGISTRY_KEY;

    for (ULONG i = 0, found = 0; ; i++)
    {
        err = RegEnumKeyW( root, i, buffer, ARRAY_SIZE(buffer) );
        if (err == ERROR_MORE_DATA) continue;
        if (err) return map_error( err );
        if (guid_from_string( buffer, class )) continue;
        if (found++ == index) return CR_SUCCESS;
    }
}

/***********************************************************************
 *           CM_Enumerate_Classes (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_Classes( ULONG index, GUID *class, ULONG flags )
{
    return CM_Enumerate_Classes_Ex( index, class, flags, NULL );
}

/***********************************************************************
 *           CM_Enumerate_Enumerators_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_Enumerators_ExW( ULONG index, WCHAR *buffer, ULONG *len, ULONG flags, HMACHINE machine )
{
    LSTATUS err;
    HKEY root;

    TRACE( "index %lu, buffer %p, len %p, flags %#lx, machine %p\n", index, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!buffer || !len) return CR_INVALID_POINTER;
    if (!*len && buffer) return CR_INVALID_DATA;
    if (flags) return CR_INVALID_FLAG;

    root = cache_root_key( HKEY_LOCAL_MACHINE, enum_rootW, NULL );
    if (root == (HKEY)-1) return CR_NO_SUCH_REGISTRY_KEY;

    if (!(err = RegEnumKeyExW( root, index, buffer, len, NULL, NULL, NULL, NULL ))) *len += 1;
    return map_error( err );
}

/***********************************************************************
 *           CM_Enumerate_Enumerators_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_Enumerators_ExA( ULONG index, char *bufferA, ULONG *lenA, ULONG flags, HMACHINE machine )
{
    WCHAR bufferW[MAX_PATH];
    DWORD lenW = ARRAY_SIZE(bufferW), maxA;
    CONFIGRET ret;

    TRACE( "index %lu, bufferA %p, lenA %p, flags %#lx, machine %p\n", index, bufferA, lenA, flags, machine );

    if (!bufferA || !lenA) return CR_INVALID_POINTER;
    if (!(maxA = *lenA) && bufferA) return CR_INVALID_DATA;

    if ((ret = CM_Enumerate_Enumerators_ExW( index, bufferW, &lenW, flags, NULL ))) return ret;
    if ((*lenA = WideCharToMultiByte( CP_ACP, 0, bufferW, lenW, NULL, 0, NULL, NULL )) > maxA || !bufferA) return CR_BUFFER_SMALL;
    WideCharToMultiByte( CP_ACP, 0, bufferW, lenW, bufferA, maxA, NULL, NULL );

    return CR_SUCCESS;
}

/***********************************************************************
 *           CM_Enumerate_EnumeratorsW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_EnumeratorsW( ULONG index, WCHAR *buffer, ULONG *len, ULONG flags )
{
    return CM_Enumerate_Enumerators_ExW( index, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Enumerate_EnumeratorsA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Enumerate_EnumeratorsA( ULONG index, char *buffer, ULONG *len, ULONG flags )
{
    return CM_Enumerate_Enumerators_ExA( index, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Class_Key_Name_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Key_Name_ExW( GUID *guid, WCHAR *name, ULONG *len, ULONG flags, HMACHINE machine )
{
    UINT capacity;

    TRACE( "guid %s, name %p, len %p, flags %#lx, machine %p\n", debugstr_guid(guid), name, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!guid || !len) return CR_INVALID_POINTER;
    if ((capacity = *len) && !name) return CR_INVALID_POINTER;

    *len = 39;
    if (capacity < *len) return CR_BUFFER_SMALL;
    guid_string( guid, name, capacity );
    return CR_SUCCESS;
}

/***********************************************************************
 *           CM_Get_Class_Key_Name_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Key_Name_ExA( GUID *class, char *nameA, ULONG *len, ULONG flags, HMACHINE machine )
{
    WCHAR nameW[39];
    CONFIGRET ret;

    if ((ret = CM_Get_Class_Key_Name_ExW( class, nameA ? nameW : NULL, len, flags, machine ))) return ret;
    if (nameA) WideCharToMultiByte( CP_ACP, 0, nameW, 39, nameA, 39, NULL, NULL );

    return CR_SUCCESS;
}

/***********************************************************************
 *           CM_Get_Class_Key_NameW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Key_NameW( GUID *class, WCHAR *name, ULONG *len, ULONG flags )
{
    return CM_Get_Class_Key_Name_ExW( class, name, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Class_Key_NameA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Key_NameA( GUID *class, char *name, ULONG *len, ULONG flags )
{
    return CM_Get_Class_Key_Name_ExA( class, name, len, flags, NULL );
}

/***********************************************************************
 *           CM_Open_Class_Key_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Class_Key_ExW( GUID *class, const WCHAR *name, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags, HMACHINE machine )
{
    BOOL open = disposition == RegDisposition_OpenExisting;
    WCHAR buffer[39];

    TRACE( "class %s, name %s, access %#lx, disposition %#lx, hkey %p, flags %#lx\n", debugstr_guid(class), debugstr_w(name), access, disposition, hkey, flags );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (name) return CR_INVALID_DATA;
    if (!hkey) return CR_INVALID_POINTER;
    if (flags & ~CM_OPEN_CLASS_KEY_BITS) return CR_INVALID_FLAG;

    if (!class) *buffer = 0;
    else guid_string( class, buffer, ARRAY_SIZE(buffer) );

    if (flags == CM_OPEN_CLASS_KEY_INSTALLER) return map_error( open_class_key( HKEY_LOCAL_MACHINE, buffer, access, open, hkey ) );
    return map_error( open_device_classes_key( HKEY_LOCAL_MACHINE, buffer, access, open, hkey ) );
}

/***********************************************************************
 *           CM_Open_Class_Key_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Class_Key_ExA( GUID *class, const char *nameA, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags, HMACHINE machine )
{
    WCHAR nameW[MAX_PATH];

    TRACE( "guid %s, nameA %s, access %#lx, disposition %#lx, hkey %p, flags %#lx\n", debugstr_guid(class), debugstr_a(nameA), access, disposition, hkey, flags );

    if (nameA) MultiByteToWideChar( CP_ACP, 0, nameA, -1, nameW, ARRAY_SIZE(nameW) );
    return CM_Open_Class_Key_ExW( class, nameA ? nameW : NULL, access, disposition, hkey, flags, machine );
}

/***********************************************************************
 *           CM_Open_Class_KeyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Class_KeyW( GUID *class, const WCHAR *name, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags )
{
    return CM_Open_Class_Key_ExW( class, name, access, disposition, hkey, flags, NULL );
}

/***********************************************************************
 *           CM_Open_Class_KeyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Class_KeyA( GUID *class, const char *name, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags )
{
    return CM_Open_Class_Key_ExA( class, name, access, disposition, hkey, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Class_Registry_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Registry_PropertyW( GUID *class, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags, HMACHINE machine )
{
    struct property prop;
    LSTATUS err;

    TRACE( "class %s, property %#lx, type %p, buffer %p, len %p, flags %#lx, machine %p\n", debugstr_guid(class), property, type, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!class) return CR_INVALID_POINTER;
    if ((err = init_registry_property( &prop, &DEVPKEY_DeviceClass_UpperFilters, property, type, buffer, len, FALSE ))) return map_error( err );

    return map_error( get_class_property( class, &prop ) );
}

/***********************************************************************
 *           CM_Get_Class_Registry_PropertyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Registry_PropertyA( GUID *class, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags, HMACHINE machine )
{
    struct property prop;
    LSTATUS err;

    TRACE( "class %s, property %#lx, type %p, buffer %p, len %p, flags %#lx, machine %p\n", debugstr_guid(class), property, type, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!class) return CR_INVALID_POINTER;
    if ((err = init_registry_property( &prop, &DEVPKEY_DeviceClass_UpperFilters, property, type, buffer, len, TRUE ))) return map_error( err );

    return map_error( get_class_property( class, &prop ) );
}

#ifndef __LIBERNT__
/***********************************************************************
 *      CM_Set_Class_Registry_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Class_Registry_PropertyW( GUID *class, ULONG property, const void *buffer,
                                                  ULONG len, ULONG flags, HMACHINE machine )
{
    FIXME( "class %s, property %#lx, buffer %p, length %#lx, flags %#lx, machine %p stub!\n",
           debugstr_guid( class ), property, buffer, len, flags, machine );
    return CR_FAILURE;
}

/***********************************************************************
 *      CM_Set_Class_Registry_PropertyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Class_Registry_PropertyA( GUID *class, ULONG property, const void *buffer,
                                                  ULONG len, ULONG flags, HMACHINE machine )
{
    FIXME( "class %s, property %#lx, buffer %p, length %#lx, flags %#lx, machine %p stub!\n",
           debugstr_guid( class ), property, buffer, len, flags, machine );
    return CR_FAILURE;
}
#endif

/***********************************************************************
 *           CM_Get_Class_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Property_ExW( const GUID *class, const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buffer, ULONG *size, ULONG flags, HMACHINE machine )
{
    struct property prop;
    LSTATUS err;

    TRACE( "class %s, key %s, type %p, buffer %p, size %p, flags %#lx, machine %p\n", debugstr_guid(class), debugstr_DEVPROPKEY(key), type, buffer, size, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
#ifdef __LIBERNT__
    if (flags & ~CM_CLASS_PROPERTY_BITS) return CR_INVALID_FLAG;
#else
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );
#endif

    if (!class) return CR_INVALID_POINTER;
    if ((err = init_property( &prop, key, type, buffer, size, TRUE ))) return map_error( err );
#ifdef __LIBERNT__
    if (flags == CM_CLASS_PROPERTY_INTERFACE) return map_error( get_interface_class_property( class, &prop ) );
#endif
    return map_error( get_class_property( class, &prop ) );
}

/***********************************************************************
 *           CM_Get_Class_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_PropertyW( const GUID *class, const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buffer, ULONG *size, ULONG flags )
{
    return CM_Get_Class_Property_ExW( class, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Class_Property_Keys_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Property_Keys_Ex( const GUID *class, DEVPROPKEY *keys, ULONG *count, ULONG flags, HMACHINE machine )
{
    LSTATUS err;

    TRACE( "class %s, keys %p, size %p, flags %#lx, machine %p\n", debugstr_guid(class), keys, count, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!class) return CR_INVALID_POINTER;
    if (!count) return CR_INVALID_POINTER;
    if (*count && !keys) return CR_INVALID_POINTER;

    err = get_class_property_keys( class, keys, count );
    if (err && err != ERROR_MORE_DATA) *count = 0;
    return map_error( err );
}

/***********************************************************************
 *           CM_Get_Class_Property_Keys (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Class_Property_Keys( const GUID *class, DEVPROPKEY *keys, ULONG *count, ULONG flags )
{
    return CM_Get_Class_Property_Keys_Ex( class, keys, count, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_Size_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_Size_ExW( ULONG *len, GUID *class, DEVINSTID_W instance_id, ULONG flags, HMACHINE machine )
{
    BOOL all = flags == CM_GET_DEVICE_INTERFACE_LIST_ALL_DEVICES;

    TRACE( "len %p, class %s, instance %s, flags %#lx, machine %p\n", len, debugstr_guid(class), debugstr_w(instance_id), flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!class) return CR_FAILURE;
    if (!len) return CR_INVALID_POINTER;
    if (flags & ~CM_GET_DEVICE_INTERFACE_LIST_BITS) return CR_INVALID_FLAG;

    *len = 0;
#ifdef __LIBERNT__
    if (instance_id && *instance_id)
    {
        struct device dev;
        if (init_device( &dev, instance_id ) || !*dev.enumerator || !*dev.device) return CR_INVALID_DEVNODE;
    }
#endif
    return map_error( enum_device_interface_list( class, instance_id, all, enum_objects_size, len ) );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_Size_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_Size_ExA( ULONG *len, GUID *class, DEVINSTID_A instance_idA, ULONG flags, HMACHINE machine )
{
    WCHAR instance_idW[MAX_PATH];

    if (instance_idA) MultiByteToWideChar( CP_ACP, 0, instance_idA, -1, instance_idW, ARRAY_SIZE(instance_idW) );
    return CM_Get_Device_Interface_List_Size_ExW( len, class, instance_idA ? instance_idW : NULL, flags, machine );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_SizeW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_SizeW( ULONG *len, GUID *class, DEVINSTID_W instance_id, ULONG flags )
{
    return CM_Get_Device_Interface_List_Size_ExW( len, class, instance_id, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_SizeA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_SizeA( ULONG *len, GUID *class, DEVINSTID_A instance_id, ULONG flags )
{
    return CM_Get_Device_Interface_List_Size_ExA( len, class, instance_id, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_ExW( GUID *class, DEVINSTID_W instance_id, WCHAR *buffer, ULONG len, ULONG flags, HMACHINE machine )
{
    struct enum_objects_append_params params = {.buffer = buffer, .len = len};
    BOOL all = flags == CM_GET_DEVICE_INTERFACE_LIST_ALL_DEVICES;

    TRACE( "class %s, instance %s, buffer %p, len %lu, flags %#lx, machine %p\n", debugstr_guid(class), debugstr_w(instance_id), buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!class) return CR_FAILURE;
    if (!buffer) return CR_INVALID_POINTER;
    if (!len) return CR_BUFFER_SMALL;
    if (flags & ~CM_GET_DEVICE_INTERFACE_LIST_BITS) return CR_INVALID_FLAG;

    memset( buffer, 0, len * sizeof(WCHAR) );
#ifdef __LIBERNT__
    if (instance_id && *instance_id)
    {
        struct device dev;
        if (init_device( &dev, instance_id ) || !*dev.enumerator || !*dev.device) return CR_INVALID_DEVNODE;
    }
#endif
    return map_error( enum_device_interface_list( class, instance_id, all, enum_objects_append, &params ) );
}

/***********************************************************************
 *           CM_Get_Device_Interface_List_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_List_ExA( GUID *class, DEVINSTID_A instance_idA, char *bufferA, ULONG len, ULONG flags, HMACHINE machine )
{
    WCHAR instance_idW[MAX_PATH], *bufferW;
    CONFIGRET ret;

    bufferW = bufferA ? malloc( len * sizeof(WCHAR) ) : NULL;
    if (instance_idA) MultiByteToWideChar( CP_ACP, 0, instance_idA, -1, instance_idW, ARRAY_SIZE(instance_idW) );
    ret = CM_Get_Device_Interface_List_ExW( class, instance_idA ? instance_idW : NULL, bufferA ? bufferW : NULL, len, flags, machine );
    if (!ret && bufferA && !WideCharToMultiByte( CP_ACP, 0, bufferW, len, bufferA, len, 0, 0 ))
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) ret = CR_BUFFER_SMALL;
        else ret = CR_FAILURE;
    }
    free( bufferW );

    return ret;
}

/***********************************************************************
 *           CM_Get_Device_Interface_ListW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_ListW( GUID *class, DEVINSTID_W instance_id, WCHAR *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_Interface_List_ExW( class, instance_id, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_ListA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_ListA( GUID *class, DEVINSTID_A instance_id, char *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_Interface_List_ExA( class, instance_id, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Open_Device_Interface_Key_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Device_Interface_Key_ExW( const WCHAR *name, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags, HMACHINE machine )
{
    BOOL open = disposition == RegDisposition_OpenExisting;
    struct device_interface iface;
    WCHAR path[MAX_PATH];
    HKEY iface_key;
    LSTATUS err;

    TRACE( "name %s, access %#lx, disposition %#lx, hkey %p, flags %#lx\n", debugstr_w(name), access, disposition, hkey, flags );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_INVALID_POINTER;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!hkey) return CR_INVALID_POINTER;
    *hkey = NULL;
    if (!name) return CR_INVALID_POINTER;
    if (flags) return CR_INVALID_FLAG;
    if (disposition & ~1UL) return CR_INVALID_DATA;
    if (init_device_interface( &iface, name )) return CR_INVALID_DATA;

    if (open_device_interface_key( &iface, KEY_ALL_ACCESS, TRUE, &iface_key )) return CR_NO_SUCH_DEVICE_INTERFACE;
    swprintf( path, ARRAY_SIZE(path), L"%s\\Device Parameters", iface.refstr );
    err = open_key( iface_key, path, access, open, hkey );
    RegCloseKey( iface_key );

    return map_error( err );
}

/***********************************************************************
 *           CM_Open_Device_Interface_Key_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Device_Interface_Key_ExA( const char *ifaceA, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags, HMACHINE machine )
{
    WCHAR ifaceW[MAX_PATH];

    TRACE( "ifaceA %s, access %#lx, disposition %#lx, hkey %p, flags %#lx\n", debugstr_a(ifaceA), access, disposition, hkey, flags );

    if (ifaceA) MultiByteToWideChar( CP_ACP, 0, ifaceA, -1, ifaceW, ARRAY_SIZE(ifaceW) );
    return CM_Open_Device_Interface_Key_ExW( ifaceA ? ifaceW : NULL, access, disposition, hkey, flags, machine );
}

/***********************************************************************
 *           CM_Open_Device_Interface_KeyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Device_Interface_KeyW( const WCHAR *iface, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags )
{
    return CM_Open_Device_Interface_Key_ExW( iface, access, disposition, hkey, flags, NULL );
}

/***********************************************************************
 *           CM_Open_Device_Interface_KeyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_Device_Interface_KeyA( const char *iface, REGSAM access, REGDISPOSITION disposition, HKEY *hkey, ULONG flags )
{
    return CM_Open_Device_Interface_Key_ExA( iface, access, disposition, hkey, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_Property_ExW( const WCHAR *name, const DEVPROPKEY *key, DEVPROPTYPE *type,
                                                       BYTE *buffer, ULONG *size, ULONG flags, HMACHINE machine )
{
    struct device_interface iface;
    struct property prop;
    LSTATUS err;

    TRACE( "name %s, key %p, type %p, buffer %p, size %p, flags %#lx\n", debugstr_w(name), key, type, buffer, size, flags);
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!name) return CR_INVALID_POINTER;
#ifdef __LIBERNT__
    if (init_device_interface( &iface, name ))
    {
        if (size) *size = 0;
        return CR_NO_SUCH_DEVICE_INTERFACE;
    }
#else
    if (init_device_interface( &iface, name )) return CR_NO_SUCH_DEVICE_INTERFACE;
#endif
    if ((err = init_property( &prop, key, type, buffer, size, TRUE ))) return map_error( err );
    if (flags) return CR_INVALID_FLAG;

    return map_error( get_device_interface_property( &iface, &prop ) );
}

/***********************************************************************
 *           CM_Get_Device_Interface_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_PropertyW( const WCHAR *iface, const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buffer, ULONG *size, ULONG flags )
{
    return CM_Get_Device_Interface_Property_ExW( iface, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_Interface_Property_Keys_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_Property_Keys_ExW( const WCHAR *name, DEVPROPKEY *buffer, ULONG *size, ULONG flags, HMACHINE machine )
{
    struct device_interface iface;
    LSTATUS err;

    TRACE( "name %s, buffer %p, size %p, flags %#lx\n", debugstr_w(name), buffer, size, flags);
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!name || !size) return CR_INVALID_POINTER;
    if (*size && !buffer) return CR_INVALID_POINTER;
    if (init_device_interface( &iface, name ))
    {
        *size = 0;
        return CR_INVALID_DATA;
    }

    err = get_device_interface_property_keys( &iface, buffer, size );
    if (err && err != ERROR_MORE_DATA) *size = 0;
    if (err == ERROR_FILE_NOT_FOUND) return CR_NO_SUCH_DEVICE_INTERFACE;
    return map_error( err );
}

/***********************************************************************
 *           CM_Get_Device_Interface_Property_KeysW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_Property_KeysW( const WCHAR *iface, DEVPROPKEY *keys, ULONG *count, ULONG flags )
{
    return CM_Get_Device_Interface_Property_Keys_ExW( iface, keys, count, flags, NULL );
}

#ifndef __LIBERNT__
/***********************************************************************
 *      CM_Get_Device_Interface_AliasW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_AliasW( const WCHAR *iface, GUID *class, WCHAR *name, ULONG *len, ULONG flags )
{
    FIXME( "iface %s, class %p, name %p, len %p, flags %#lx stub!\n", debugstr_w(iface), class, name, len, flags );
    return CR_FAILURE;
}

/***********************************************************************
 *      CM_Get_Device_Interface_AliasA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_Interface_AliasA( const char *iface, GUID *class, char *name, ULONG *len, ULONG flags )
{
    FIXME( "iface %s, class %p, name %p, len %p, flags %#lx stub!\n", debugstr_a(iface), class, name, len, flags );
    return CR_FAILURE;
}
#endif

/***********************************************************************
 *           CM_Get_Device_ID_List_Size_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_Size_ExW( ULONG *len, const WCHAR *filter, ULONG flags, HMACHINE machine )
{
    BOOL all = !(flags & CM_GETIDLIST_FILTER_PRESENT);
    LSTATUS err;
    GUID guid;

    TRACE( "len %p, filter %s, flags %#lx, machine %p\n", len, debugstr_w(filter), flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!len) return CR_INVALID_POINTER;
    if (flags & ~CM_GETIDLIST_FILTER_BITS) return CR_INVALID_FLAG;

    *len = 0;
    if (flags & CM_GETIDLIST_FILTER_CLASS && filter && guid_from_string( filter, &guid )) return CR_INVALID_DATA;
    if ((flags & CM_GETIDLIST_FILTER_ENUMERATOR) && !filter) return CR_INVALID_POINTER;
    if (!(flags &= ~(CM_GETIDLIST_DONOTGENERATE | CM_GETIDLIST_FILTER_PRESENT))) filter = NULL;

    switch (flags)
    {
    case 0:                                      err = enum_devices( NULL, NULL, NULL, all, enum_objects_size, len ); break;
    case CM_GETIDLIST_FILTER_ENUMERATOR:         err = enum_devices( filter, NULL, NULL, all, enum_objects_size, len ); break;
    case CM_GETIDLIST_FILTER_CLASS:              err = enum_devices( NULL, &DEVPKEY_Device_ClassGuid, filter, all, enum_objects_size, len ); break;
#ifdef __LIBERNT__
    case CM_GETIDLIST_FILTER_SERVICE:            err = enum_devices( NULL, filter && !*filter ? NULL : &DEVPKEY_Device_Service, filter, all, enum_objects_size, len ); break;
#else
    case CM_GETIDLIST_FILTER_SERVICE:            err = enum_devices( NULL, &DEVPKEY_Device_Service, filter, all, enum_objects_size, len ); break;
#endif
    case CM_GETIDLIST_FILTER_BUSRELATIONS:       err = get_device_strings( filter, &DEVPKEY_Device_BusRelations, len, NULL ); break;
    case CM_GETIDLIST_FILTER_TRANSPORTRELATIONS: err = get_device_strings( filter, &DEVPKEY_Device_TransportRelations, len, NULL ); break;
    case CM_GETIDLIST_FILTER_EJECTRELATIONS:     err = get_device_strings( filter, &DEVPKEY_Device_EjectionRelations, len, NULL ); break;
    case CM_GETIDLIST_FILTER_POWERRELATIONS:     err = get_device_strings( filter, &DEVPKEY_Device_PowerRelations, len, NULL ); break;
    case CM_GETIDLIST_FILTER_REMOVALRELATIONS:   err = get_device_strings( filter, &DEVPKEY_Device_RemovalRelations, len, NULL ); break;
    default: FIXME( "Unsupported flags %#lx\n", flags ); return CR_INVALID_FLAG;
    }

    return map_error( err );
}

/***********************************************************************
 *           CM_Get_Device_ID_List_Size_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_Size_ExA( ULONG *len, const char *filterA, ULONG flags, HMACHINE machine )
{
    WCHAR filterW[MAX_PATH];

    if (filterA) MultiByteToWideChar( CP_ACP, 0, filterA, -1, filterW, ARRAY_SIZE(filterW) );
    return CM_Get_Device_ID_List_Size_ExW( len, filterA ? filterW : NULL, flags, machine );
}

/***********************************************************************
 *           CM_Get_Device_ID_List_SizeW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_SizeW( ULONG *len, const WCHAR *filter, ULONG flags )
{
    return CM_Get_Device_ID_List_Size_ExW( len, filter, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_ID_List_SizeA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_SizeA( ULONG *len, const char *filter, ULONG flags )
{
    return CM_Get_Device_ID_List_Size_ExA( len, filter, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_ID_List_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_ExW( const WCHAR *filter, WCHAR *buffer, ULONG len, ULONG flags, HMACHINE machine )
{
    struct enum_objects_append_params params = {.buffer = buffer, .len = len};
    BOOL all = !(flags & CM_GETIDLIST_FILTER_PRESENT);
    LSTATUS err;
    GUID guid;

    TRACE( "filter %s, buffer %p, len %lu, flags %#lx, machine %p\n", debugstr_w(filter), buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (!buffer) return CR_INVALID_POINTER;
    if (!len) return buffer ? CR_INVALID_POINTER : CR_BUFFER_SMALL;
    if (flags & ~CM_GETIDLIST_FILTER_BITS) return CR_INVALID_FLAG;

    *buffer = 0;
    if (flags & CM_GETIDLIST_FILTER_CLASS && filter && guid_from_string( filter, &guid )) return CR_INVALID_DATA;
    if ((flags & CM_GETIDLIST_FILTER_ENUMERATOR) && !filter) return CR_INVALID_POINTER;
    if (!(flags &= ~(CM_GETIDLIST_DONOTGENERATE | CM_GETIDLIST_FILTER_PRESENT))) filter = NULL;

    switch (flags)
    {
    case 0:                                      err = enum_devices( NULL, NULL, NULL, all, enum_objects_append, &params ); break;
    case CM_GETIDLIST_FILTER_ENUMERATOR:         err = enum_devices( filter, NULL, NULL, all, enum_objects_append, &params ); break;
    case CM_GETIDLIST_FILTER_CLASS:              err = enum_devices( NULL, &DEVPKEY_Device_ClassGuid, filter, all, enum_objects_append, &params ); break;
#ifdef __LIBERNT__
    case CM_GETIDLIST_FILTER_SERVICE:            err = enum_devices( NULL, filter && !*filter ? NULL : &DEVPKEY_Device_Service, filter, all, enum_objects_append, &params ); break;
#else
    case CM_GETIDLIST_FILTER_SERVICE:            err = enum_devices( NULL, &DEVPKEY_Device_Service, filter, all, enum_objects_append, &params ); break;
#endif
    case CM_GETIDLIST_FILTER_BUSRELATIONS:       err = get_device_strings( filter, &DEVPKEY_Device_BusRelations, &len, buffer ); break;
    case CM_GETIDLIST_FILTER_TRANSPORTRELATIONS: err = get_device_strings( filter, &DEVPKEY_Device_TransportRelations, &len, buffer ); break;
    case CM_GETIDLIST_FILTER_EJECTRELATIONS:     err = get_device_strings( filter, &DEVPKEY_Device_EjectionRelations, &len, buffer ); break;
    case CM_GETIDLIST_FILTER_POWERRELATIONS:     err = get_device_strings( filter, &DEVPKEY_Device_PowerRelations, &len, buffer ); break;
    case CM_GETIDLIST_FILTER_REMOVALRELATIONS:   err = get_device_strings( filter, &DEVPKEY_Device_RemovalRelations, &len, buffer ); break;
    default: WARN( "Unsupported flags %#lx\n", flags ); return CR_INVALID_FLAG;
    }

    return map_error( err );
}

/***********************************************************************
 *           CM_Get_Device_ID_List_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_List_ExA( const char *filterA, char *bufferA, ULONG len, ULONG flags, HMACHINE machine )
{
    WCHAR filterW[MAX_PATH], *bufferW;
    CONFIGRET ret;

    bufferW = bufferA ? malloc( len * sizeof(WCHAR) ) : NULL;
    if (filterA) MultiByteToWideChar( CP_ACP, 0, filterA, -1, filterW, ARRAY_SIZE(filterW) );
    ret = CM_Get_Device_ID_List_ExW( filterA ? filterW : NULL, bufferA ? bufferW : NULL, len, flags, machine );
    if (!ret && bufferA && len && !WideCharToMultiByte( CP_ACP, 0, bufferW, len, bufferA, len, 0, 0 ))
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) ret = CR_BUFFER_SMALL;
        else ret = CR_FAILURE;
    }
    free( bufferW );

    return ret;
}

/***********************************************************************
 *           CM_Get_Device_ID_ListW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_ListW( const WCHAR *filter, WCHAR *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_ID_List_ExW( filter, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_ID_ListA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_ListA( const char *filter, char *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_ID_List_ExA( filter, buffer, len, flags, NULL );
}

#ifndef __LIBERNT__
/***********************************************************************
 *           CM_Locate_DevNode_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Locate_DevNode_ExW( DEVINST *node, DEVINSTID_W instance_id, ULONG flags, HMACHINE machine )
{
    const WCHAR *instance = instance_id && *instance_id ? instance_id : L"HTREE\\ROOT\\0";
    struct device dev;
    LSTATUS err;
    HKEY hkey;

    TRACE( "node %p, instance_id %s, flags %#lx, machine %p\n", node, debugstr_w(instance_id), flags, machine );
    if (machine) FIXME( "machine %p not implemented!\n", machine );
    if (!node) return CR_INVALID_POINTER;
    *node = 0;
    if (flags & ~CM_LOCATE_DEVNODE_BITS) return CR_INVALID_FLAG;
    /* Registry-backed lookup already includes nonpresent (PHANTOM) devices.
     * Cancelling a pending PnP removal needs a separate server operation. */
    if (flags & CM_LOCATE_DEVNODE_CANCELREMOVE)
        FIXME( "cancel removal not implemented!\n" );

    if (init_device( &dev, instance )) return CR_INVALID_DEVICE_ID;

    EnterCriticalSection( &devnode_cs );

    if ((*node = devnodes_lookup( &dev ))) err = ERROR_SUCCESS;
    else if (!(err = open_device_key( HKEY_LOCAL_MACHINE, &dev, KEY_ALL_ACCESS, TRUE, &hkey )))
    {
        err = devnodes_append( &dev, node );
        RegCloseKey( hkey );
    }

    LeaveCriticalSection( &devnode_cs );

    return map_error_node( err );
}

/***********************************************************************
 *           CM_Locate_DevNode_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Locate_DevNode_ExA( DEVINST *node, DEVINSTID_A instance_idA, ULONG flags, HMACHINE machine )
{
    WCHAR instance_idW[MAX_PATH];

    TRACE( "node %p, instance_idA %s, flags %#lx, machine %p\n", node, debugstr_a(instance_idA), flags, machine );

    if (instance_idA) MultiByteToWideChar( CP_ACP, 0, instance_idA, -1, instance_idW, ARRAY_SIZE(instance_idW) );
    return CM_Locate_DevNode_ExW( node, instance_idA ? instance_idW : NULL, flags, NULL );
}

/***********************************************************************
 *           CM_Locate_DevNodeW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Locate_DevNodeW( DEVINST *node, DEVINSTID_W instance_id, ULONG flags )
{
    return CM_Locate_DevNode_ExW( node, instance_id, flags, NULL );
}

/***********************************************************************
 *           CM_Locate_DevNodeA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Locate_DevNodeA( DEVINST *node, DEVINSTID_A instance_id, ULONG flags )
{
    return CM_Locate_DevNode_ExA( node, instance_id, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Parent (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Parent( DEVINST *parent, DEVINST node, ULONG flags )
{
    return CM_Get_Parent_Ex( parent, node, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Parent_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Parent_Ex( DEVINST *parent, DEVINST node, ULONG flags, HMACHINE machine )
{
    WCHAR parent_id[MAX_DEVICE_ID_LEN];
    DEVPROPTYPE type;
    struct device dev;
    struct property prop;
    DWORD size = sizeof(parent_id);

    TRACE( "parent %p, node %#lx, flags %#lx, machine %p\n", parent, node, flags, machine );
    if (machine) FIXME( "machine %p not implemented!\n", machine );

    if (!parent) return CR_INVALID_POINTER;
    *parent = 0;

    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;

    init_property( &prop, &DEVPKEY_Device_Parent, &type, (BYTE *)parent_id, &size, TRUE );
    if (get_device_property( HKEY_LOCAL_MACHINE, &dev, &prop )) return CR_NO_SUCH_DEVNODE;

    return CM_Locate_DevNodeW( parent, parent_id, 0 );
}
#endif

/***********************************************************************
 *           CM_Get_Device_ID_Size_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_Size_Ex( ULONG *len, DEVINST node, ULONG flags, HMACHINE machine )
{
    struct device dev;

    TRACE( "len %p, node %#lx, flags %#lx, machine %p\n", len, node, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!len) return CR_INVALID_POINTER;
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;

    *len = wcslen( dev.enumerator );
    if (*dev.device) *len += 1 + wcslen( dev.device );
    if (*dev.instance) *len += 1 + wcslen( dev.instance );

    return CR_SUCCESS;
}

/***********************************************************************
 *           CM_Get_Device_ID_Size (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_Size( ULONG *len, DEVINST node, ULONG flags )
{
    return CM_Get_Device_ID_Size_Ex( len, node, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_ID_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_ExW( DEVINST node, WCHAR *buffer, ULONG len, ULONG flags, HMACHINE machine )
{
    WCHAR path[MAX_PATH];
    struct device dev;
    ULONG path_len;

    TRACE( "node %#lx, buffer %p, len %lu, flags %#lx, machine %p\n", node, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!buffer) return CR_INVALID_POINTER;
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;
#ifdef __LIBERNT__
    if (!len) return CR_INVALID_POINTER;
#endif

    path_len = swprintf( path, ARRAY_SIZE(path), L"%s", dev.enumerator );
    if (*dev.device) path_len += swprintf( path + path_len, ARRAY_SIZE(path) - path_len, L"\\%s", dev.device );
    if (*dev.instance) path_len += swprintf( path + path_len, ARRAY_SIZE(path) - path_len, L"\\%s", dev.instance );
#ifdef __LIBERNT__
    wcsupr( path );
#endif

    if (path_len > len) return CR_BUFFER_SMALL;
    memcpy( buffer, path, path_len * sizeof(WCHAR) );
    if (path_len < len) buffer[path_len] = 0;

    return CR_SUCCESS;
}

/***********************************************************************
 *           CM_Get_Device_ID_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_ID_ExA( DEVINST node, char *bufferA, ULONG len, ULONG flags, HMACHINE machine )
{
    WCHAR *bufferW;
    CONFIGRET ret;

    bufferW = bufferA ? malloc( (len + 1) * sizeof(WCHAR) ) : NULL;
    ret = CM_Get_Device_ID_ExW( node, bufferA ? bufferW : NULL, len + 1, flags, machine );
    if (!ret && bufferA && len && !WideCharToMultiByte( CP_ACP, 0, bufferW, -1, bufferA, len, 0, 0 ))
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) ret = CR_BUFFER_SMALL;
        else ret = CR_FAILURE;
    }
    free( bufferW );

    return ret;
}

/***********************************************************************
 *           CM_Get_Device_IDW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_IDW( DEVINST node, WCHAR *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_ID_ExW( node, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_Device_IDA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Device_IDA( DEVINST node, char *buffer, ULONG len, ULONG flags )
{
    return CM_Get_Device_ID_ExA( node, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Open_DevNode_Key_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_DevNode_Key_Ex( DEVINST node, REGSAM access, ULONG profile, REGDISPOSITION disposition, HKEY *hkey, ULONG flags, HMACHINE machine )
{
    BOOL open = disposition == RegDisposition_OpenExisting;
    HKEY root = HKEY_LOCAL_MACHINE, dev_key;
    struct device dev;
    LSTATUS err;

    TRACE( "node %#lx, access %#lx, profile %lu, disposition %#lx, hkey %p, flags %#lx, machine %p\n", node, access, profile, disposition, hkey, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif

    if (devnode_get_device( node, &dev )) return CR_NO_SUCH_DEVNODE;
    if ((flags & (CM_REGISTRY_USER | CM_REGISTRY_CONFIG)) == (CM_REGISTRY_USER | CM_REGISTRY_CONFIG)) return CR_INVALID_FLAG;

    if (flags & CM_REGISTRY_CONFIG) root = HKEY_CURRENT_CONFIG;
    else if (flags & CM_REGISTRY_USER) root = HKEY_CURRENT_USER;

    if (flags & CM_REGISTRY_SOFTWARE)
    {
        WCHAR driver[MAX_PATH];
        DWORD len = sizeof(driver);

#ifdef __LIBERNT__
        /* The driver value is read whatever access the caller asks for on the software key */
        if ((err = open_device_key( HKEY_LOCAL_MACHINE, &dev, KEY_QUERY_VALUE, open, &dev_key ))) return map_error( err );
#else
        if ((err = open_device_key( HKEY_LOCAL_MACHINE, &dev, access, open, &dev_key ))) return map_error( err );
#endif
        if (RegQueryValueExW( dev_key, L"Driver", NULL, NULL, (BYTE *)driver, &len )) err = ERROR_NOT_FOUND;
        RegCloseKey( dev_key );

        if (!err) err = open_class_key( root, driver, access, open, hkey );
        return map_error( err );
    }

    if (root != HKEY_LOCAL_MACHINE) return map_error( open_device_key( root, &dev, access, open, hkey ) );

    if ((err = open_device_key( root, &dev, access, open, &dev_key ))) return map_error( err );
    err = open_key( dev_key, L"Device Parameters", access, open, hkey );
    RegCloseKey( dev_key );

    return map_error( err );
}

/***********************************************************************
 *           CM_Open_DevNode_Key (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Open_DevNode_Key( DEVINST node, REGSAM access, ULONG profile, REGDISPOSITION disposition, HKEY *hkey, ULONG flags )
{
    return CM_Open_DevNode_Key_Ex( node, access, profile, disposition, hkey, flags, NULL );
}

/***********************************************************************
 *           CM_Get_DevNode_Registry_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Registry_Property_ExW( DEVINST node, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags, HMACHINE machine )
{
    struct property prop;
    struct device dev;
    LSTATUS err;

    TRACE( "node %#lx, property %#lx, type %p, buffer %p, len %p, flags %#lx, machine %p\n", node, property, type, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

#ifdef __LIBERNT__
    if (CfgmgrIsKernelDevNodeProperty( property ))
        return CfgmgrGetDevNodeRegistryPropertyW( node, property, type, buffer, len, flags, machine );
#endif
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;
    if ((err = init_registry_property( &prop, &DEVPKEY_Device_DeviceDesc, property, type, buffer, len, FALSE ))) return map_error( err );

    return map_error( get_device_property( HKEY_LOCAL_MACHINE, &dev, &prop ) );
}

/***********************************************************************
 *           CM_Get_DevNode_Registry_Property_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Registry_Property_ExA( DEVINST node, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags, HMACHINE machine )
{
    struct property prop;
    struct device dev;
    LSTATUS err;

    TRACE( "node %#lx, property %#lx, type %p, buffer %p, len %p, flags %#lx, machine %p\n", node, property, type, buffer, len, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

#ifdef __LIBERNT__
    if (CfgmgrIsKernelDevNodeProperty( property ))
        return CfgmgrGetDevNodeRegistryPropertyA( node, property, type, buffer, len, flags, machine );
#endif
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;
    if ((err = init_registry_property( &prop, &DEVPKEY_Device_DeviceDesc, property, type, buffer, len, TRUE ))) return map_error( err );

    return map_error( get_device_property( HKEY_LOCAL_MACHINE, &dev, &prop ) );
}

/***********************************************************************
 *           CM_Get_DevNode_Registry_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Registry_PropertyW( DEVINST node, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags )
{
    return CM_Get_DevNode_Registry_Property_ExW( node, property, type, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_DevNode_Registry_PropertyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Registry_PropertyA( DEVINST node, ULONG property, ULONG *type, void *buffer, ULONG *len, ULONG flags )
{
    return CM_Get_DevNode_Registry_Property_ExA( node, property, type, buffer, len, flags, NULL );
}

/***********************************************************************
 *           CM_Get_DevNode_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Property_ExW( DEVINST node, const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buffer, ULONG *size, ULONG flags, HMACHINE machine )
{
    struct property prop;
    struct device dev;
    LSTATUS err;

    TRACE( "node %#lx, key %s, type %p, buffer %p, size %p, flags %#lx, machine %p\n", node, debugstr_DEVPROPKEY(key), type, buffer, size, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;
    if ((err = init_property( &prop, key, type, buffer, size, TRUE ))) return map_error( err );

    return map_error( get_device_property( HKEY_LOCAL_MACHINE, &dev, &prop ) );
}

/***********************************************************************
 *           CM_Get_DevNode_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_PropertyW( DEVINST node, const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buffer, ULONG *size, ULONG flags )
{
    return CM_Get_DevNode_Property_ExW( node, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Get_DevNode_Property_Keys_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Property_Keys_Ex( DEVINST node, DEVPROPKEY *keys, ULONG *count, ULONG flags, HMACHINE machine )
{
    struct device dev;
    LSTATUS err;

    TRACE( "node %#lx, keys %p, count %p, flags %#lx, machine %p\n", node, keys, count, flags, machine );
#ifdef __LIBERNT__
    if (!CfgmgrIsValidMachine( machine )) return CR_FAILURE;
#else
    if (machine) FIXME( "machine %p not implemented!\n", machine );
#endif
    if (flags) FIXME( "flags %#lx not implemented!\n", flags );

    if (!count) return CR_INVALID_POINTER;
    if (*count && !keys) return CR_INVALID_POINTER;
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;

    err = get_device_property_keys( HKEY_LOCAL_MACHINE, &dev, keys, count );
    if (err && err != ERROR_MORE_DATA) *count = 0;
    if (err == ERROR_FILE_NOT_FOUND) return CR_NO_SUCH_DEVICE_INTERFACE;
    return map_error( err );
}

/***********************************************************************
 *           CM_Get_DevNode_Property_Keys (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Property_Keys( DEVINST node, DEVPROPKEY *keys, ULONG *count, ULONG flags )
{
    return CM_Get_DevNode_Property_Keys_Ex( node, keys, count, flags, NULL );
}

#ifndef __LIBERNT__
/***********************************************************************
 *             CM_Get_Child_Ex  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Child_Ex( DEVINST *child, DEVINST node, ULONG flags, HMACHINE machine )
{
    FIXME( "child %p, node %#lx, flags %#lx, machine %p stub!\n", child, node, flags, machine );
    return CR_SUCCESS;
}

/***********************************************************************
 *             CM_Get_Child  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Child( DEVINST *child, DEVINST node, ULONG flags )
{
    return CM_Get_Child_Ex( child, node, flags, NULL );
}

/***********************************************************************
 *              CM_Create_DevNodeW  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Create_DevNodeW( DEVINST *node, DEVINSTID_W instance_id, DEVINST parent, ULONG flags )
{
    FIXME( "node %p, instance_id %s, parent %#lx, flags %#lx stub\n", node, debugstr_w(instance_id), parent, flags );
    return CR_SUCCESS;
}

/***********************************************************************
 *              CM_Create_DevNodeA  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Create_DevNodeA( DEVINST *node, DEVINSTID_A instance_id, DEVINST parent, ULONG flags )
{
    FIXME( "node %p, instance_id %s, parent %#lx, flags %#lx stub\n", node, debugstr_a(instance_id), parent, flags );
    return CR_SUCCESS;
}

/***********************************************************************
 *      CM_Get_DevNode_Status_Ex (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Status_Ex( ULONG *status, ULONG *problem, DEVINST node, ULONG flags, HMACHINE machine )
{
    FIXME( "status %p, problem %p, node %#lx, flags %#lx, machine %p stub!\n", status, problem,
           node, flags, machine );
    return CR_SUCCESS;
}

/***********************************************************************
 *      CM_Get_DevNode_Status (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_DevNode_Status( ULONG *status, ULONG *problem, DEVINST node, ULONG flags )
{
    return CM_Get_DevNode_Status_Ex( status, problem, node, flags, NULL );
}

/***********************************************************************
 *             CM_Get_Sibling_Ex  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Sibling_Ex( DEVINST *sibling, DEVINST node, ULONG flags, HMACHINE machine )
{
    FIXME( "sibling %p, node %#lx, flags %#lx, machine %p stub!\n", sibling, node, flags, machine );
    return CR_FAILURE;
}

/***********************************************************************
 *             CM_Get_Sibling  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Get_Sibling( DEVINST *sibling, DEVINST node, ULONG flags )
{
    return CM_Get_Sibling_Ex( sibling, node, flags, NULL );
}

/***********************************************************************
 *              CM_Reenumerate_DevNode_Ex  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Reenumerate_DevNode_Ex( DEVINST node, ULONG flags, HMACHINE machine )
{
    FIXME( "node %#lx, flags %#lx, machine %p stub!\n", node, flags, machine );
    return CR_FAILURE;
}

/***********************************************************************
 *              CM_Reenumerate_DevNode  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Reenumerate_DevNode( DEVINST node, ULONG flags )
{
    return CM_Reenumerate_DevNode_Ex( node, flags, NULL );
}

/***********************************************************************
 *              CM_Request_Device_EjectA  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Request_Device_EjectA( DEVINST node, PNP_VETO_TYPE *type, char *name, ULONG length, ULONG flags )
{
    FIXME( "node %#lx, type %p, name %p, length %#lx, flags %#lx stub!\n", node, type, name, length, flags );
    return CR_SUCCESS;
}

/***********************************************************************
 *              CM_Request_Device_EjectW  (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Request_Device_EjectW( DEVINST node, PNP_VETO_TYPE *type, WCHAR *name, ULONG length, ULONG flags )
{
    FIXME( "node %#lx, type %p, name %p, length %#lx, flags %#lx stub!\n", node, type, name, length, flags );
    return CR_SUCCESS;
}
#endif

/***********************************************************************
 *      CMP_WaitNoPendingInstallEvents  (cfgmgr32.@)
 */
DWORD WINAPI CMP_WaitNoPendingInstallEvents( DWORD timeout )
{
    HANDLE event;
    DWORD result;

    event = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\PnP_No_Pending_Install_Events");
    if (!event)
        return WAIT_FAILED;

    result = WaitForSingleObject(event, timeout);
    CloseHandle(event);
    return result;
}

/***********************************************************************
 *      CM_Get_Version (cfgmgr32.@)
 */
WORD WINAPI CM_Get_Version( void )
{
    TRACE( "\n" );
    return 0x0400;
}

#ifndef __LIBERNT__
CONFIGRET WINAPI CM_Request_Eject_PC( void )
{
    FIXME( "stub\n" );
    return CR_FAILURE;
}
#endif

#ifdef __LIBERNT__
static LSTATUS set_property( HKEY base, const WCHAR *prefix, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size )
{
    WCHAR path[MAX_PATH];
    LSTATUS err;
    HKEY hkey;

    propkey_string( key, prefix, path, ARRAY_SIZE(path) );
    switch (type)
    {
    case DEVPROP_TYPE_EMPTY:
        err = RegDeleteKeyW( base, path );
        break;
    case DEVPROP_TYPE_NULL:
        if (!(err = RegOpenKeyExW( base, path, 0, KEY_SET_VALUE, &hkey )))
        {
            err = RegDeleteValueW( hkey, NULL );
            RegCloseKey( hkey );
        }
        break;
    default:
        if (!(err = RegCreateKeyExW( base, path, 0, NULL, 0, KEY_SET_VALUE, NULL, &hkey, NULL )))
        {
            err = RegSetValueExW( hkey, NULL, 0, 0xffff0000 | (0xffff & type), buffer, size );
            RegCloseKey( hkey );
        }
        break;
    }
    return err == ERROR_FILE_NOT_FOUND ? ERROR_NOT_FOUND : err;
}

static CONFIGRET check_set_property( const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size )
{
    if (size && !buffer) return CR_INVALID_POINTER;
    if (!key) return CR_FAILURE;
    if ((type == DEVPROP_TYPE_EMPTY || type == DEVPROP_TYPE_NULL) && size) return CR_INVALID_DATA;
    if (type != DEVPROP_TYPE_EMPTY && type != DEVPROP_TYPE_NULL && !size) return CR_INVALID_DATA;
    return CR_SUCCESS;
}

static BOOL is_read_only_device_property( const DEVPROPKEY *key )
{
    static const DEVPROPKEY *const keys[] =
    {
        &DEVPKEY_Device_InstanceId, &DEVPKEY_Device_Parent, &DEVPKEY_Device_Children, &DEVPKEY_Device_Siblings,
        &DEVPKEY_Device_DevNodeStatus, &DEVPKEY_Device_ProblemCode, &DEVPKEY_Device_ContainerId,
    };

    for (UINT i = 0; i < ARRAY_SIZE(keys); i++)
        if (!memcmp( keys[i], key, sizeof(*key) )) return TRUE;
    return FALSE;
}

/***********************************************************************
 *           CM_Set_DevNode_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_DevNode_Property_ExW( DEVINST node, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags, HMACHINE machine )
{
    struct device dev;
    CONFIGRET cr;
    LSTATUS err;
    HKEY hkey;

    TRACE( "node %#lx, key %s, type %#lx, buffer %p, size %lu, flags %#lx, machine %p\n", node, debugstr_DEVPROPKEY(key), type, buffer, size, flags, machine );

    if (!CfgmgrIsValidMachine( machine )) return CR_INVALID_POINTER;
    if (flags & 0x7fffffff) return CR_INVALID_FLAG;
    if (!node) return CR_INVALID_DEVNODE;
    if ((cr = check_set_property( key, type, buffer, size ))) return cr;
    if (devnode_get_device( node, &dev )) return CR_INVALID_DEVNODE;
    if (is_read_only_device_property( key )) return CR_ACCESS_DENIED;

    if ((err = open_device_key( HKEY_LOCAL_MACHINE, &dev, KEY_ALL_ACCESS, TRUE, &hkey ))) return map_error( err );
    err = set_property( hkey, L"Properties\\", key, type, buffer, size );
    RegCloseKey( hkey );
    return map_error( err );
}

/***********************************************************************
 *           CM_Set_DevNode_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_DevNode_PropertyW( DEVINST node, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags )
{
    return CM_Set_DevNode_Property_ExW( node, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Set_Class_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Class_Property_ExW( const GUID *class, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags, HMACHINE machine )
{
    WCHAR path[39];
    CONFIGRET cr;
    LSTATUS err;
    HKEY hkey;

    TRACE( "class %s, key %s, type %#lx, buffer %p, size %lu, flags %#lx, machine %p\n", debugstr_guid(class), debugstr_DEVPROPKEY(key), type, buffer, size, flags, machine );

    if (!CfgmgrIsValidMachine( machine )) return CR_INVALID_POINTER;
    if (flags & 0x7ffffffe) return CR_INVALID_FLAG;
    if (!class) return CR_INVALID_POINTER;
    if ((cr = check_set_property( key, type, buffer, size ))) return cr;

    guid_string( class, path, ARRAY_SIZE(path) );
    if (flags & CM_CLASS_PROPERTY_INTERFACE)
        err = open_device_classes_key( HKEY_LOCAL_MACHINE, path, KEY_ALL_ACCESS, TRUE, &hkey );
    else
        err = open_class_key( HKEY_LOCAL_MACHINE, path, KEY_ALL_ACCESS, TRUE, &hkey );
    if (err) return err == ERROR_FILE_NOT_FOUND ? CR_NO_SUCH_REGISTRY_KEY : map_error( err );

    err = set_property( hkey, L"Properties\\", key, type, buffer, size );
    RegCloseKey( hkey );
    return map_error( err );
}

/***********************************************************************
 *           CM_Set_Class_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Class_PropertyW( const GUID *class, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags )
{
    return CM_Set_Class_Property_ExW( class, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Set_Device_Interface_Property_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Device_Interface_Property_ExW( const WCHAR *name, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags, HMACHINE machine )
{
    struct device_interface iface;
    WCHAR prefix[MAX_PATH];
    CONFIGRET cr;
    LSTATUS err;
    HKEY hkey;

    TRACE( "name %s, key %s, type %#lx, buffer %p, size %lu, flags %#lx, machine %p\n", debugstr_w(name), debugstr_DEVPROPKEY(key), type, buffer, size, flags, machine );

    if (!CfgmgrIsValidMachine( machine )) return CR_INVALID_POINTER;
    if (flags & 0x7fffffff) return CR_INVALID_FLAG;
    if (!name) return CR_INVALID_POINTER;
    if ((cr = check_set_property( key, type, buffer, size ))) return cr;
    if (init_device_interface( &iface, name )) return CR_NO_SUCH_DEVICE_INTERFACE;
    if (!memcmp( &DEVPKEY_DeviceInterface_Enabled, key, sizeof(*key) ) ||
        !memcmp( &DEVPKEY_DeviceInterface_ClassGuid, key, sizeof(*key) ) ||
        !memcmp( &DEVPKEY_Device_InstanceId, key, sizeof(*key) ))
        return CR_ACCESS_DENIED;

    if (open_device_interface_key( &iface, KEY_ALL_ACCESS, TRUE, &hkey )) return CR_NO_SUCH_DEVICE_INTERFACE;
    swprintf( prefix, ARRAY_SIZE(prefix), L"%s\\Properties\\", iface.refstr );
    err = set_property( hkey, prefix, key, type, buffer, size );
    RegCloseKey( hkey );
    return map_error( err );
}

/***********************************************************************
 *           CM_Set_Device_Interface_PropertyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Set_Device_Interface_PropertyW( const WCHAR *name, const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buffer, ULONG size, ULONG flags )
{
    return CM_Set_Device_Interface_Property_ExW( name, key, type, buffer, size, flags, NULL );
}

/***********************************************************************
 *           CM_Delete_Device_Interface_Key_ExW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Delete_Device_Interface_Key_ExW( const WCHAR *name, ULONG flags, HMACHINE machine )
{
    struct device_interface iface;
    WCHAR path[MAX_PATH];
    LSTATUS err;
    HKEY hkey;

    TRACE( "name %s, flags %#lx, machine %p\n", debugstr_w(name), flags, machine );

    if (!CfgmgrIsValidMachine( machine )) return CR_INVALID_POINTER;
    if (!name) return CR_INVALID_POINTER;
    if (flags) return CR_INVALID_FLAG;
    if (init_device_interface( &iface, name )) return CR_NO_SUCH_DEVICE_INTERFACE;

    if (open_device_interface_key( &iface, KEY_ALL_ACCESS, TRUE, &hkey )) return CR_NO_SUCH_DEVICE_INTERFACE;
    swprintf( path, ARRAY_SIZE(path), L"%s\\Device Parameters", iface.refstr );
    err = RegDeleteTreeW( hkey, path );
    RegCloseKey( hkey );
    if (err == ERROR_FILE_NOT_FOUND) return CR_NO_SUCH_REGISTRY_KEY;
    return map_error( err );
}

/***********************************************************************
 *           CM_Delete_Device_Interface_KeyW (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Delete_Device_Interface_KeyW( const WCHAR *name, ULONG flags )
{
    return CM_Delete_Device_Interface_Key_ExW( name, flags, NULL );
}

/***********************************************************************
 *           CM_Delete_Device_Interface_Key_ExA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Delete_Device_Interface_Key_ExA( const char *name, ULONG flags, HMACHINE machine )
{
    WCHAR nameW[MAX_PATH];

    if (name) MultiByteToWideChar( CP_ACP, 0, name, -1, nameW, ARRAY_SIZE(nameW) );
    return CM_Delete_Device_Interface_Key_ExW( name ? nameW : NULL, flags, machine );
}

/***********************************************************************
 *           CM_Delete_Device_Interface_KeyA (cfgmgr32.@)
 */
CONFIGRET WINAPI CM_Delete_Device_Interface_KeyA( const char *name, ULONG flags )
{
    return CM_Delete_Device_Interface_Key_ExA( name, flags, NULL );
}
#endif
