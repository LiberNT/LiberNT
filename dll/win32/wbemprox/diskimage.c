/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     MSFT_DiskImage of the storage namespace
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <stdarg.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "wbemcli.h"
#include "virtdisk.h"

#include "wbemprox_private.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wbemprox);

#define DISKIMAGE_ACCESS_READ_WRITE 2
#define DISKIMAGE_ACCESS_READ_ONLY 3

static const GUID DiskImageVendorMicrosoft =
    { 0xec984aec, 0xa0f9, 0x47e9, { 0x90, 0x1f, 0x71, 0x41, 0x5a, 0x66, 0x34, 0x5b } };

static ULONG diskimage_device_id( UINT32 storage_type )
{
    switch (storage_type)
    {
    case DISKIMAGE_STORAGE_ISO:  return VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    case DISKIMAGE_STORAGE_VHD:  return VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    case DISKIMAGE_STORAGE_VHDX: return VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    default:                     return VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
    }
}

UINT32 diskimage_type_from_path( const WCHAR *path )
{
    const WCHAR *extension = wcsrchr( path, '.' );

    if (!extension) return DISKIMAGE_STORAGE_UNKNOWN;
    if (!wcsicmp( extension, L".iso" )) return DISKIMAGE_STORAGE_ISO;
    if (!wcsicmp( extension, L".vhd" )) return DISKIMAGE_STORAGE_VHD;
    if (!wcsicmp( extension, L".vhdx" )) return DISKIMAGE_STORAGE_VHDX;
    return DISKIMAGE_STORAGE_UNKNOWN;
}

static DWORD diskimage_open( const WCHAR *path, UINT32 storage_type, VIRTUAL_DISK_ACCESS_MASK mask, HANDLE *handle )
{
    VIRTUAL_STORAGE_TYPE type;

    type.DeviceId = diskimage_device_id( storage_type );
    type.VendorId = DiskImageVendorMicrosoft;
    if (type.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN) return ERROR_NOT_SUPPORTED;
    return OpenVirtualDisk( &type, path, mask, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, handle );
}

BOOL diskimage_query( const WCHAR *path, UINT32 storage_type, struct diskimage_state *state )
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    GET_VIRTUAL_DISK_INFO info;
    WCHAR device[MAX_PATH];
    const WCHAR *digits;
    ULONG size;
    HANDLE handle;

    memset( state, 0, sizeof(*state) );
    state->number = WBEMPROX_NULL_UINT32;
    if (!GetFileAttributesExW( path, GetFileExInfoStandard, &data ) || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return FALSE;
    if (diskimage_open( path, storage_type, VIRTUAL_DISK_ACCESS_GET_INFO, &handle )) return FALSE;

    state->file_size = ((UINT64)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    size = sizeof(info);
    info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    if (!GetVirtualDiskInformation( handle, &size, &info, NULL ))
    {
        state->size = info.Size.VirtualSize;
        state->logical_sector_size = info.Size.SectorSize;
        state->block_size = (storage_type == DISKIMAGE_STORAGE_ISO) ? 0 : info.Size.BlockSize;
    }
    size = sizeof(device);
    if (!GetVirtualDiskPhysicalPath( handle, &size, device ))
    {
        state->attached = TRUE;
        state->device_path = wcsdup( device );
        digits = device + wcslen( device );
        while (digits > device && iswdigit( digits[-1] )) digits--;
        if (*digits) state->number = wcstoul( digits, NULL, 10 );
    }
    CloseHandle( handle );
    return TRUE;
}

static HRESULT diskimage_key( IWbemClassObject *obj, WCHAR **path, UINT32 *storage_type )
{
    VARIANT value;
    HRESULT hr;

    hr = IWbemClassObject_Get( obj, L"StorageType", 0, &value, NULL, NULL );
    if (hr != S_OK) return hr;
    *storage_type = V_VT(&value) == VT_I4 ? V_I4(&value) : DISKIMAGE_STORAGE_UNKNOWN;
    VariantClear( &value );
    hr = IWbemClassObject_Get( obj, L"ImagePath", 0, &value, NULL, NULL );
    if (hr != S_OK) return hr;
    if (V_VT(&value) != VT_BSTR || !(*path = wcsdup( V_BSTR(&value) ))) hr = WBEM_E_INVALID_PARAMETER;
    VariantClear( &value );
    return hr;
}

static HRESULT diskimage_mount_error( const WCHAR *path, DWORD error )
{
    DWORD attributes;

    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return WBEM_E_NOT_FOUND;
    attributes = GetFileAttributesW( path );
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) return WBEM_E_NOT_FOUND;
    return WBEM_E_FAILED;
}

static HRESULT diskimage_finish( const WCHAR *method, const WCHAR *path, UINT32 storage_type, IWbemClassObject **out )
{
    IWbemClassObject *sig, *out_params = NULL, *image = NULL;
    WCHAR *object_path, *cursor;
    VARIANT value;
    HRESULT hr;

    if (!out) return S_OK;
    hr = create_signature( WBEMPROX_NAMESPACE_MS_WINDOWS_STORAGE, L"MSFT_DiskImage", method, PARAM_OUT, &sig );
    if (hr != S_OK) return hr;
    hr = IWbemClassObject_SpawnInstance( sig, 0, &out_params );
    IWbemClassObject_Release( sig );
    if (hr != S_OK) return hr;

    set_variant( VT_UI4, 0, NULL, &value );
    hr = IWbemClassObject_Put( out_params, L"ReturnValue", 0, &value, CIM_UINT32 );
    if (hr == S_OK && (object_path = malloc( (wcslen( path ) * 2 + 64) * sizeof(WCHAR) )))
    {
        wcscpy( object_path, L"MSFT_DiskImage.ImagePath=\"" );
        cursor = object_path + wcslen( object_path );
        for (; *path; path++)
        {
            if (*path == '\\' || *path == '"') *cursor++ = '\\';
            *cursor++ = *path;
        }
        swprintf( cursor, 32, L"\",StorageType=%u", storage_type );
        if (get_object( WBEMPROX_NAMESPACE_MS_WINDOWS_STORAGE, object_path, &image ) == S_OK)
        {
            V_VT(&value) = VT_UNKNOWN;
            V_UNKNOWN(&value) = (IUnknown *)image;
            IWbemClassObject_Put( out_params, L"DiskImage", 0, &value, CIM_OBJECT );
            IWbemClassObject_Release( image );
        }
        free( object_path );
    }
    if (hr == S_OK) *out = out_params;
    else IWbemClassObject_Release( out_params );
    return hr;
}

HRESULT diskimage_mount( IWbemClassObject *obj, IWbemContext *context, IWbemClassObject *in, IWbemClassObject **out )
{
    ATTACH_VIRTUAL_DISK_FLAG flags = ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME;
    UINT32 storage_type, access = 0;
    BOOL no_drive_letter = FALSE;
    VIRTUAL_DISK_ACCESS_MASK mask;
    WCHAR *path = NULL;
    VARIANT value;
    HANDLE handle;
    DWORD error;
    HRESULT hr;

    TRACE("%p, %p, %p, %p\n", obj, context, in, out);

    if (out) *out = NULL;
    hr = diskimage_key( obj, &path, &storage_type );
    if (hr != S_OK) return hr;
    if (in)
    {
        if (IWbemClassObject_Get( in, L"Access", 0, &value, NULL, NULL ) == S_OK)
        {
            if (V_VT(&value) == VT_I4) access = V_I4(&value);
            VariantClear( &value );
        }
        if (IWbemClassObject_Get( in, L"NoDriveLetter", 0, &value, NULL, NULL ) == S_OK)
        {
            if (V_VT(&value) == VT_BOOL) no_drive_letter = V_BOOL(&value) != VARIANT_FALSE;
            VariantClear( &value );
        }
    }

    if (access && access != DISKIMAGE_ACCESS_READ_WRITE && access != DISKIMAGE_ACCESS_READ_ONLY)
    {
        hr = WBEM_E_INVALID_PARAMETER;
        goto done;
    }
    if (storage_type == DISKIMAGE_STORAGE_ISO && access == DISKIMAGE_ACCESS_READ_WRITE)
    {
        hr = WBEM_E_ACCESS_DENIED;
        goto done;
    }
    if (storage_type == DISKIMAGE_STORAGE_ISO || access == DISKIMAGE_ACCESS_READ_ONLY)
    {
        flags |= ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY;
        mask = (storage_type == DISKIMAGE_STORAGE_ISO) ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_ATTACH_RO;
    }
    else
    {
        mask = VIRTUAL_DISK_ACCESS_ATTACH_RW;
    }
    if (no_drive_letter) flags |= ATTACH_VIRTUAL_DISK_FLAG_NO_DRIVE_LETTER;

    error = diskimage_open( path, storage_type, mask, &handle );
    if (!error)
    {
        error = AttachVirtualDisk( handle, NULL, flags, 0, NULL, NULL );
        CloseHandle( handle );
    }
    hr = error ? diskimage_mount_error( path, error ) : diskimage_finish( L"Mount", path, storage_type, out );

done:
    free( path );
    return hr;
}

HRESULT diskimage_dismount( IWbemClassObject *obj, IWbemContext *context, IWbemClassObject *in, IWbemClassObject **out )
{
    UINT32 storage_type;
    WCHAR *path = NULL;
    HANDLE handle;
    DWORD error;
    HRESULT hr;

    TRACE("%p, %p, %p, %p\n", obj, context, in, out);

    if (out) *out = NULL;
    hr = diskimage_key( obj, &path, &storage_type );
    if (hr != S_OK) return hr;
    error = diskimage_open( path, storage_type,
                            storage_type == DISKIMAGE_STORAGE_ISO ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_DETACH,
                            &handle );
    if (!error)
    {
        error = DetachVirtualDisk( handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0 );
        CloseHandle( handle );
    }
    if (!error) hr = diskimage_finish( L"Dismount", path, storage_type, out );
    free( path );
    return hr;
}
