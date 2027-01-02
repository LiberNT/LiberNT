/*
 * PROJECT:     LiberNT Windows.Management.Deployment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows.ApplicationModel.Package objects of the packages in the index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

#include "private.h"
#include "roapi.h"
#include "shlwapi.h"
#include "appxindex.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(appx);

enum name_field
{
    FIELD_NAME,
    FIELD_VERSION,
    FIELD_ARCHITECTURE,
    FIELD_RESOURCE,
    FIELD_PUBLISHER_ID,
    FIELD_COUNT
};

enum package_string
{
    STRING_PATH,
    STRING_PUBLISHER,
    STRING_DISPLAY_NAME,
    STRING_PUBLISHER_DISPLAY_NAME,
    STRING_DESCRIPTION,
    STRING_LOGO,
    STRING_COUNT
};

static const WCHAR *const string_values[STRING_COUNT] =
{
    APPX_VALUE_PATH,
    APPX_VALUE_PUBLISHER,
    APPX_VALUE_DISPLAY_NAME,
    APPX_VALUE_PUBLISHER_DISPLAY_NAME,
    APPX_VALUE_DESCRIPTION,
    APPX_VALUE_LOGO,
};

/* What the index said when the object was made. It never changes, so the objects of a package share it without a lock. */
struct package
{
    IPackage IPackage_iface;
    IPackage2 IPackage2_iface;
    IPackage3 IPackage3_iface;
    IPackage4 IPackage4_iface;
    LONG ref;
    WCHAR *strings[STRING_COUNT];
    ULONGLONG install_time;
    boolean is_signed;
    WCHAR full_name[APPX_FULL_NAME_SIZE];
    WCHAR family_name[APPX_FAMILY_NAME_SIZE];
    struct
    {
        const WCHAR *text;
        UINT32 length;
    } fields[FIELD_COUNT];
};

static HRESULT get_string( const WCHAR *text, UINT32 length, HSTRING *value )
{
    if (!value) return E_POINTER;
    return WindowsCreateString( text, length, value );
}

static HRESULT get_boolean( boolean result, boolean *value )
{
    if (!value) return E_POINTER;
    *value = result;
    return S_OK;
}

/* The methods an object shares with every other one; <pfx>_destroy frees what it holds */
#define DEFINE_OBJECT( pfx, iface_type, impl_type, class_name_text )                               \
    static inline impl_type *impl_from_##iface_type( iface_type *iface )                           \
    {                                                                                              \
        return CONTAINING_RECORD( iface, impl_type, iface_type##_iface );                          \
    }                                                                                              \
    static ULONG WINAPI pfx##_AddRef( iface_type *iface )                                          \
    {                                                                                              \
        ULONG ref = InterlockedIncrement( &impl_from_##iface_type( iface )->ref );                 \
        assert( ref > 1 );                                                                         \
        return ref;                                                                                \
    }                                                                                              \
    static ULONG WINAPI pfx##_Release( iface_type *iface )                                         \
    {                                                                                              \
        impl_type *impl = impl_from_##iface_type( iface );                                         \
        ULONG ref = InterlockedDecrement( &impl->ref );                                            \
        assert( ref != ~0u );                                                                      \
        if (!ref) pfx##_destroy( impl );                                                           \
        return ref;                                                                                \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetIids( iface_type *iface, ULONG *iid_count, IID **iids )         \
    {                                                                                              \
        FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );                \
        return E_NOTIMPL;                                                                          \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetRuntimeClassName( iface_type *iface, HSTRING *class_name )      \
    {                                                                                              \
        TRACE( "iface %p, class_name %p.\n", iface, class_name );                                  \
        return get_string( class_name_text, ARRAY_SIZE(class_name_text) - 1, class_name );         \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetTrustLevel( iface_type *iface, TrustLevel *trust_level )        \
    {                                                                                              \
        TRACE( "iface %p, trust_level %p.\n", iface, trust_level );                                \
        *trust_level = BaseTrust;                                                                  \
        return S_OK;                                                                               \
    }

static BOOL is_object_iid( REFIID iid )
{
    return IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) || IsEqualGUID( iid, &IID_IAgileObject );
}

static HRESULT no_interface( REFIID iid, void **out )
{
    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static HRESULT return_interface( void *iface, void **out )
{
    IInspectable_AddRef( (IInspectable *)iface );
    *out = iface;
    return S_OK;
}

/*
 * Windows.ApplicationModel.PackageId
 */

struct package_id
{
    IPackageId IPackageId_iface;
    LONG ref;
    struct package *package;
};

static void package_id_destroy( struct package_id *impl )
{
    IPackage_Release( &impl->package->IPackage_iface );
    free( impl );
}

DEFINE_OBJECT( package_id, IPackageId, struct package_id, L"Windows.ApplicationModel.PackageId" )

static HRESULT WINAPI package_id_QueryInterface( IPackageId *iface, REFIID iid, void **out )
{
    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (is_object_iid( iid ) || IsEqualGUID( iid, &IID_IPackageId )) return return_interface( iface, out );
    return no_interface( iid, out );
}

static HRESULT package_id_get_field( IPackageId *iface, enum name_field field, HSTRING *value )
{
    struct package *package = impl_from_IPackageId( iface )->package;

    TRACE( "iface %p, field %d, value %p.\n", iface, field, value );
    return get_string( package->fields[field].text, package->fields[field].length, value );
}

static HRESULT WINAPI package_id_get_Name( IPackageId *iface, HSTRING *value )
{
    return package_id_get_field( iface, FIELD_NAME, value );
}

static HRESULT WINAPI package_id_get_Version( IPackageId *iface, PackageVersion *value )
{
    ULONGLONG version = AppxNameVersion( impl_from_IPackageId( iface )->package->full_name );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    value->Major = (UINT16)(version >> 48);
    value->Minor = (UINT16)(version >> 32);
    value->Build = (UINT16)(version >> 16);
    value->Revision = (UINT16)version;
    return S_OK;
}

static HRESULT WINAPI package_id_get_Architecture( IPackageId *iface, ProcessorArchitecture *value )
{
    static const struct
    {
        const WCHAR *name;
        ProcessorArchitecture architecture;
    } architectures[] =
    {
        { L"x86", ProcessorArchitecture_X86 },
        { L"x64", ProcessorArchitecture_X64 },
        { L"arm", ProcessorArchitecture_Arm },
        { L"arm64", ProcessorArchitecture_Arm64 },
        { L"x86a64", ProcessorArchitecture_X86OnArm64 },
        { L"neutral", ProcessorArchitecture_Neutral },
    };
    struct package *package = impl_from_IPackageId( iface )->package;
    UINT i;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = ProcessorArchitecture_Unknown;
    for (i = 0; i < ARRAY_SIZE(architectures); i++)
    {
        if (CompareStringOrdinal( package->fields[FIELD_ARCHITECTURE].text, package->fields[FIELD_ARCHITECTURE].length,
                                  architectures[i].name, -1, TRUE ) == CSTR_EQUAL)
            *value = architectures[i].architecture;
    }
    return S_OK;
}

static HRESULT WINAPI package_id_get_ResourceId( IPackageId *iface, HSTRING *value )
{
    return package_id_get_field( iface, FIELD_RESOURCE, value );
}

static HRESULT WINAPI package_id_get_Publisher( IPackageId *iface, HSTRING *value )
{
    const WCHAR *publisher = impl_from_IPackageId( iface )->package->strings[STRING_PUBLISHER];

    TRACE( "iface %p, value %p.\n", iface, value );
    return get_string( publisher, wcslen( publisher ), value );
}

static HRESULT WINAPI package_id_get_PublisherId( IPackageId *iface, HSTRING *value )
{
    return package_id_get_field( iface, FIELD_PUBLISHER_ID, value );
}

static HRESULT WINAPI package_id_get_FullName( IPackageId *iface, HSTRING *value )
{
    const WCHAR *name = impl_from_IPackageId( iface )->package->full_name;

    TRACE( "iface %p, value %p.\n", iface, value );
    return get_string( name, wcslen( name ), value );
}

static HRESULT WINAPI package_id_get_FamilyName( IPackageId *iface, HSTRING *value )
{
    const WCHAR *name = impl_from_IPackageId( iface )->package->family_name;

    TRACE( "iface %p, value %p.\n", iface, value );
    return get_string( name, wcslen( name ), value );
}

static const struct IPackageIdVtbl package_id_vtbl =
{
    package_id_QueryInterface,
    package_id_AddRef,
    package_id_Release,
    /* IInspectable methods */
    package_id_GetIids,
    package_id_GetRuntimeClassName,
    package_id_GetTrustLevel,
    /* IPackageId methods */
    package_id_get_Name,
    package_id_get_Version,
    package_id_get_Architecture,
    package_id_get_ResourceId,
    package_id_get_Publisher,
    package_id_get_PublisherId,
    package_id_get_FullName,
    package_id_get_FamilyName,
};

/*
 * Windows.ApplicationModel.PackageStatus
 */

struct package_status
{
    IPackageStatus IPackageStatus_iface;
    LONG ref;
};

static void package_status_destroy( struct package_status *impl )
{
    free( impl );
}

DEFINE_OBJECT( package_status, IPackageStatus, struct package_status, L"Windows.ApplicationModel.PackageStatus" )

static HRESULT WINAPI package_status_QueryInterface( IPackageStatus *iface, REFIID iid, void **out )
{
    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (is_object_iid( iid ) || IsEqualGUID( iid, &IID_IPackageStatus )) return return_interface( iface, out );
    return no_interface( iid, out );
}

/* Readers of the index see complete packages only. TODO: a package whose folder is gone */
static HRESULT WINAPI package_status_VerifyIsOK( IPackageStatus *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( TRUE, value );
}

#define DEFINE_STATUS( name )                                                                      \
    static HRESULT WINAPI package_status_get_##name( IPackageStatus *iface, boolean *value )       \
    {                                                                                              \
        TRACE( "iface %p, value %p.\n", iface, value );                                            \
        return get_boolean( FALSE, value );                                                        \
    }

DEFINE_STATUS( NotAvailable )
DEFINE_STATUS( PackageOffline )
DEFINE_STATUS( DataOffline )
DEFINE_STATUS( Disabled )
DEFINE_STATUS( NeedsRemediation )
DEFINE_STATUS( LicenseIssue )
DEFINE_STATUS( Modified )
DEFINE_STATUS( Tampered )
DEFINE_STATUS( DependencyIssue )
DEFINE_STATUS( Servicing )
DEFINE_STATUS( DeploymentInProgress )

static const struct IPackageStatusVtbl package_status_vtbl =
{
    package_status_QueryInterface,
    package_status_AddRef,
    package_status_Release,
    /* IInspectable methods */
    package_status_GetIids,
    package_status_GetRuntimeClassName,
    package_status_GetTrustLevel,
    /* IPackageStatus methods */
    package_status_VerifyIsOK,
    package_status_get_NotAvailable,
    package_status_get_PackageOffline,
    package_status_get_DataOffline,
    package_status_get_Disabled,
    package_status_get_NeedsRemediation,
    package_status_get_LicenseIssue,
    package_status_get_Modified,
    package_status_get_Tampered,
    package_status_get_DependencyIssue,
    package_status_get_Servicing,
    package_status_get_DeploymentInProgress,
};

/*
 * Windows.Storage.StorageFolder of the install folder
 */

struct package_folder
{
    IStorageFolder IStorageFolder_iface;
    IStorageItem IStorageItem_iface;
    LONG ref;
    WCHAR *path;
};

static void package_folder_destroy( struct package_folder *impl )
{
    free( impl->path );
    free( impl );
}

DEFINE_OBJECT( package_folder, IStorageFolder, struct package_folder, L"Windows.Storage.StorageFolder" )

static HRESULT WINAPI package_folder_QueryInterface( IStorageFolder *iface, REFIID iid, void **out )
{
    struct package_folder *impl = impl_from_IStorageFolder( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (is_object_iid( iid ) || IsEqualGUID( iid, &IID_IStorageFolder )) return return_interface( iface, out );
    if (IsEqualGUID( iid, &IID_IStorageItem )) return return_interface( &impl->IStorageItem_iface, out );
    return no_interface( iid, out );
}

/* TODO: file access through the folder of a package */
static HRESULT WINAPI package_folder_CreateFileAsyncOverloadDefaultOptions( IStorageFolder *iface, HSTRING name,
                                                                            IAsyncOperation_StorageFile **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_CreateFileAsync( IStorageFolder *iface, HSTRING name, CreationCollisionOption options,
                                                      IAsyncOperation_StorageFile **operation )
{
    FIXME( "iface %p, name %s, options %d, operation %p stub!\n", iface, debugstr_hstring( name ), options, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_CreateFolderAsyncOverloadDefaultOptions( IStorageFolder *iface, HSTRING name,
                                                                              IAsyncOperation_StorageFolder **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_CreateFolderAsync( IStorageFolder *iface, HSTRING name, CreationCollisionOption options,
                                                        IAsyncOperation_StorageFolder **operation )
{
    FIXME( "iface %p, name %s, options %d, operation %p stub!\n", iface, debugstr_hstring( name ), options, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetFileAsync( IStorageFolder *iface, HSTRING name, IAsyncOperation_StorageFile **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetFolderAsync( IStorageFolder *iface, HSTRING name, IAsyncOperation_StorageFolder **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetItemAsync( IStorageFolder *iface, HSTRING name, IAsyncOperation_IStorageItem **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetFilesAsyncOverloadDefaultOptionsStartAndCount( IStorageFolder *iface,
                                                                                       IAsyncOperation_IVectorView_StorageFile **operation )
{
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetFoldersAsyncOverloadDefaultOptionsStartAndCount( IStorageFolder *iface,
                                                                                         IAsyncOperation_IVectorView_StorageFolder **operation )
{
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_folder_GetItemsAsyncOverloadDefaultStartAndCount( IStorageFolder *iface,
                                                                                IAsyncOperation_IVectorView_IStorageItem **operation )
{
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static const struct IStorageFolderVtbl package_folder_vtbl =
{
    package_folder_QueryInterface,
    package_folder_AddRef,
    package_folder_Release,
    /* IInspectable methods */
    package_folder_GetIids,
    package_folder_GetRuntimeClassName,
    package_folder_GetTrustLevel,
    /* IStorageFolder methods */
    package_folder_CreateFileAsyncOverloadDefaultOptions,
    package_folder_CreateFileAsync,
    package_folder_CreateFolderAsyncOverloadDefaultOptions,
    package_folder_CreateFolderAsync,
    package_folder_GetFileAsync,
    package_folder_GetFolderAsync,
    package_folder_GetItemAsync,
    package_folder_GetFilesAsyncOverloadDefaultOptionsStartAndCount,
    package_folder_GetFoldersAsyncOverloadDefaultOptionsStartAndCount,
    package_folder_GetItemsAsyncOverloadDefaultStartAndCount,
};

DEFINE_IINSPECTABLE( package_item, IStorageItem, struct package_folder, IStorageFolder_iface )

static HRESULT WINAPI package_item_RenameAsyncOverloadDefaultOptions( IStorageItem *iface, HSTRING name, IAsyncAction **operation )
{
    FIXME( "iface %p, name %s, operation %p stub!\n", iface, debugstr_hstring( name ), operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_item_RenameAsync( IStorageItem *iface, HSTRING name, NameCollisionOption option, IAsyncAction **operation )
{
    FIXME( "iface %p, name %s, option %d, operation %p stub!\n", iface, debugstr_hstring( name ), option, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_item_DeleteAsyncOverloadDefaultOptions( IStorageItem *iface, IAsyncAction **operation )
{
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_item_DeleteAsync( IStorageItem *iface, StorageDeleteOption option, IAsyncAction **operation )
{
    FIXME( "iface %p, option %d, operation %p stub!\n", iface, option, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_item_GetBasicPropertiesAsync( IStorageItem *iface, IAsyncOperation_BasicProperties **operation )
{
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static HRESULT WINAPI package_item_get_Name( IStorageItem *iface, HSTRING *value )
{
    const WCHAR *path = impl_from_IStorageItem( iface )->path, *name = wcsrchr( path, '\\' );

    TRACE( "iface %p, value %p.\n", iface, value );

    /* The root of a volume has no name after its separator */
    name = name && name[1] ? name + 1 : path;
    return get_string( name, wcslen( name ), value );
}

static HRESULT WINAPI package_item_get_Path( IStorageItem *iface, HSTRING *value )
{
    const WCHAR *path = impl_from_IStorageItem( iface )->path;

    TRACE( "iface %p, value %p.\n", iface, value );
    return get_string( path, wcslen( path ), value );
}

static HRESULT package_item_read_attributes( IStorageItem *iface, WIN32_FILE_ATTRIBUTE_DATA *data )
{
    if (GetFileAttributesExW( impl_from_IStorageItem( iface )->path, GetFileExInfoStandard, data ))
        return S_OK;
    return HRESULT_FROM_WIN32( GetLastError() );
}

static HRESULT WINAPI package_item_get_Attributes( IStorageItem *iface, FileAttributes *value )
{
    const DWORD known = FileAttributes_ReadOnly | FileAttributes_Directory | FileAttributes_Archive | FileAttributes_Temporary;
    WIN32_FILE_ATTRIBUTE_DATA data;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    if (FAILED(hr = package_item_read_attributes( iface, &data ))) return hr;
    *value = data.dwFileAttributes & known;
    return S_OK;
}

static HRESULT WINAPI package_item_get_DateCreated( IStorageItem *iface, DateTime *value )
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    if (FAILED(hr = package_item_read_attributes( iface, &data ))) return hr;
    value->UniversalTime = ((INT64)data.ftCreationTime.dwHighDateTime << 32) | data.ftCreationTime.dwLowDateTime;
    return S_OK;
}

static HRESULT WINAPI package_item_IsOfType( IStorageItem *iface, StorageItemTypes type, boolean *value )
{
    TRACE( "iface %p, type %d, value %p.\n", iface, type, value );
    return get_boolean( type == StorageItemTypes_Folder, value );
}

static const struct IStorageItemVtbl package_item_vtbl =
{
    package_item_QueryInterface,
    package_item_AddRef,
    package_item_Release,
    /* IInspectable methods */
    package_item_GetIids,
    package_item_GetRuntimeClassName,
    package_item_GetTrustLevel,
    /* IStorageItem methods */
    package_item_RenameAsyncOverloadDefaultOptions,
    package_item_RenameAsync,
    package_item_DeleteAsyncOverloadDefaultOptions,
    package_item_DeleteAsync,
    package_item_GetBasicPropertiesAsync,
    package_item_get_Name,
    package_item_get_Path,
    package_item_get_Attributes,
    package_item_get_DateCreated,
    package_item_IsOfType,
};

/*
 * Windows.ApplicationModel.Package
 */

static void package_destroy( struct package *impl )
{
    UINT i;

    for (i = 0; i < STRING_COUNT; i++) AppxIndexFree( impl->strings[i] );
    free( impl );
}

DEFINE_OBJECT( package, IPackage, struct package, L"Windows.ApplicationModel.Package" )

static HRESULT WINAPI package_QueryInterface( IPackage *iface, REFIID iid, void **out )
{
    struct package *impl = impl_from_IPackage( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (is_object_iid( iid ) || IsEqualGUID( iid, &IID_IPackage )) return return_interface( iface, out );
    if (IsEqualGUID( iid, &IID_IPackage2 )) return return_interface( &impl->IPackage2_iface, out );
    if (IsEqualGUID( iid, &IID_IPackage3 )) return return_interface( &impl->IPackage3_iface, out );
    if (IsEqualGUID( iid, &IID_IPackage4 )) return return_interface( &impl->IPackage4_iface, out );
    return no_interface( iid, out );
}

static HRESULT WINAPI package_get_Id( IPackage *iface, IPackageId **value )
{
    struct package_id *id;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(id = calloc( 1, sizeof(*id) ))) return E_OUTOFMEMORY;
    id->IPackageId_iface.lpVtbl = &package_id_vtbl;
    id->ref = 1;
    id->package = impl_from_IPackage( iface );
    IPackage_AddRef( iface );
    *value = &id->IPackageId_iface;
    return S_OK;
}

/* The index has the path the package was registered with, a folder that is gone keeps it */
static WCHAR *get_real_path( const WCHAR *path )
{
    WCHAR *buffer, *real = NULL;
    HANDLE folder;

    folder = CreateFileW( path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL );
    if (folder == INVALID_HANDLE_VALUE) return wcsdup( path );
    if ((buffer = malloc( APPX_PATH_SIZE * sizeof(WCHAR) )))
    {
        real = wcsdup( AppxFinalPath( folder, buffer ) ? path : buffer );
        free( buffer );
    }
    CloseHandle( folder );
    return real;
}

static HRESULT WINAPI package_get_InstalledLocation( IPackage *iface, IStorageFolder **value )
{
    struct package_folder *folder;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(folder = calloc( 1, sizeof(*folder) ))) return E_OUTOFMEMORY;
    folder->IStorageFolder_iface.lpVtbl = &package_folder_vtbl;
    folder->IStorageItem_iface.lpVtbl = &package_item_vtbl;
    folder->ref = 1;
    if (!(folder->path = get_real_path( impl_from_IPackage( iface )->strings[STRING_PATH] )))
    {
        free( folder );
        return E_OUTOFMEMORY;
    }
    *value = &folder->IStorageFolder_iface;
    return S_OK;
}

/* The service refuses framework packages and packages that depend on one */
static HRESULT WINAPI package_get_IsFramework( IPackage *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( FALSE, value );
}

static HRESULT WINAPI package_get_Dependencies( IPackage *iface, IVectorView_Package **value )
{
    IVector_IInspectable *vector;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = NULL;
    if (FAILED(hr = package_vector_create( &vector ))) return hr;
    hr = IVector_IInspectable_GetView( vector, (IVectorView_IInspectable **)value );
    IVector_IInspectable_Release( vector );
    return hr;
}

static const struct IPackageVtbl package_vtbl =
{
    package_QueryInterface,
    package_AddRef,
    package_Release,
    /* IInspectable methods */
    package_GetIids,
    package_GetRuntimeClassName,
    package_GetTrustLevel,
    /* IPackage methods */
    package_get_Id,
    package_get_InstalledLocation,
    package_get_IsFramework,
    package_get_Dependencies,
};

DEFINE_IINSPECTABLE( package2, IPackage2, struct package, IPackage_iface )

/* TODO: resolve ms-resource names of the manifest */
static HRESULT package2_get_string( IPackage2 *iface, enum package_string string, HSTRING *value )
{
    const WCHAR *text = impl_from_IPackage2( iface )->strings[string];

    TRACE( "iface %p, string %d, value %p.\n", iface, string, value );
    return get_string( text, wcslen( text ), value );
}

static HRESULT WINAPI package2_get_DisplayName( IPackage2 *iface, HSTRING *value )
{
    return package2_get_string( iface, STRING_DISPLAY_NAME, value );
}

static HRESULT WINAPI package2_get_PublisherDisplayName( IPackage2 *iface, HSTRING *value )
{
    return package2_get_string( iface, STRING_PUBLISHER_DISPLAY_NAME, value );
}

static HRESULT WINAPI package2_get_Description( IPackage2 *iface, HSTRING *value )
{
    return package2_get_string( iface, STRING_DESCRIPTION, value );
}

static HRESULT WINAPI package2_get_Logo( IPackage2 *iface, IUriRuntimeClass **value )
{
    static const WCHAR class_name[] = L"Windows.Foundation.Uri";
    struct package *impl = impl_from_IPackage2( iface );
    IUriRuntimeClassFactory *factory;
    HSTRING_HEADER header;
    HSTRING string;
    SIZE_T size;
    DWORD length;
    WCHAR *path, *url;
    HRESULT hr;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = NULL;
    size = wcslen( impl->strings[STRING_PATH] ) + wcslen( impl->strings[STRING_LOGO] ) + 2;
    /* Each character can become three escaped bytes of three characters */
    length = (DWORD)(size * 9 + ARRAY_SIZE(L"file:///"));
    if (!(path = malloc( (size + length) * sizeof(WCHAR) ))) return E_OUTOFMEMORY;
    url = path + size;
    swprintf( path, size, L"%s\\%s", impl->strings[STRING_PATH], impl->strings[STRING_LOGO] );

    hr = UrlCreateFromPathW( path, url, &length, 0 );
    if (SUCCEEDED(hr)) hr = WindowsCreateStringReference( class_name, ARRAY_SIZE(class_name) - 1, &header, &string );
    if (SUCCEEDED(hr)) hr = RoGetActivationFactory( string, &IID_IUriRuntimeClassFactory, (void **)&factory );
    if (SUCCEEDED(hr))
    {
        hr = WindowsCreateStringReference( url, length, &header, &string );
        if (SUCCEEDED(hr)) hr = IUriRuntimeClassFactory_CreateUri( factory, string, value );
        IUriRuntimeClassFactory_Release( factory );
    }
    free( path );
    return hr;
}

static HRESULT WINAPI package2_get_IsResourcePackage( IPackage2 *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( FALSE, value );
}

static HRESULT WINAPI package2_get_IsBundle( IPackage2 *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( FALSE, value );
}

/* Every package is registered from an unpacked folder, which takes developer mode */
static HRESULT WINAPI package2_get_IsDevelopmentMode( IPackage2 *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( !impl_from_IPackage2( iface )->is_signed, value );
}

static const struct IPackage2Vtbl package2_vtbl =
{
    package2_QueryInterface,
    package2_AddRef,
    package2_Release,
    /* IInspectable methods */
    package2_GetIids,
    package2_GetRuntimeClassName,
    package2_GetTrustLevel,
    /* IPackage2 methods */
    package2_get_DisplayName,
    package2_get_PublisherDisplayName,
    package2_get_Description,
    package2_get_Logo,
    package2_get_IsResourcePackage,
    package2_get_IsBundle,
    package2_get_IsDevelopmentMode,
};

DEFINE_IINSPECTABLE( package3, IPackage3, struct package, IPackage_iface )

static HRESULT WINAPI package3_get_Status( IPackage3 *iface, IPackageStatus **value )
{
    struct package_status *status;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(status = calloc( 1, sizeof(*status) ))) return E_OUTOFMEMORY;
    status->IPackageStatus_iface.lpVtbl = &package_status_vtbl;
    status->ref = 1;
    *value = &status->IPackageStatus_iface;
    return S_OK;
}

static HRESULT WINAPI package3_get_InstalledDate( IPackage3 *iface, DateTime *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    value->UniversalTime = impl_from_IPackage3( iface )->install_time;
    return S_OK;
}

static HRESULT WINAPI package3_GetAppListEntriesAsync( IPackage3 *iface, IAsyncOperation_IVectorView_AppListEntry **operation )
{
    /* TODO: the applications of a package */
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static const struct IPackage3Vtbl package3_vtbl =
{
    package3_QueryInterface,
    package3_AddRef,
    package3_Release,
    /* IInspectable methods */
    package3_GetIids,
    package3_GetRuntimeClassName,
    package3_GetTrustLevel,
    /* IPackage3 methods */
    package3_get_Status,
    package3_get_InstalledDate,
    package3_GetAppListEntriesAsync,
};

DEFINE_IINSPECTABLE( package4, IPackage4, struct package, IPackage_iface )

static HRESULT WINAPI package4_get_SignatureKind( IPackage4 *iface, PackageSignatureKind *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    /* TODO: Windows 11 tells the store and enterprise certificates apart */
    *value = impl_from_IPackage4( iface )->is_signed ? PackageSignatureKind_Developer : PackageSignatureKind_None;
    return S_OK;
}

static HRESULT WINAPI package4_get_IsOptional( IPackage4 *iface, boolean *value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_boolean( FALSE, value );
}

static HRESULT WINAPI package4_VerifyContentIntegrityAsync( IPackage4 *iface, IAsyncOperation_boolean **operation )
{
    /* TODO: verify the files of a package */
    FIXME( "iface %p, operation %p stub!\n", iface, operation );
    return E_NOTIMPL;
}

static const struct IPackage4Vtbl package4_vtbl =
{
    package4_QueryInterface,
    package4_AddRef,
    package4_Release,
    /* IInspectable methods */
    package4_GetIids,
    package4_GetRuntimeClassName,
    package4_GetTrustLevel,
    /* IPackage4 methods */
    package4_get_SignatureKind,
    package4_get_IsOptional,
    package4_VerifyContentIntegrityAsync,
};

const WCHAR *package_get_publisher( IPackage *iface )
{
    assert( iface->lpVtbl == &package_vtbl );
    return impl_from_IPackage( iface )->strings[STRING_PUBLISHER];
}

static BOOL split_full_name( struct package *impl )
{
    const WCHAR *start = impl->full_name, *end;
    UINT i;

    for (i = 0; i < FIELD_COUNT; i++, start = end + 1)
    {
        if (!(end = wcschr( start, '_' ))) end = start + wcslen( start );
        if ((*end == 0) != (i == FIELD_COUNT - 1)) return FALSE;
        impl->fields[i].text = start;
        impl->fields[i].length = end - start;
    }
    return TRUE;
}

/* Fails with ERROR_FILE_NOT_FOUND when the package was removed after its name was read */
HRESULT package_create( const WCHAR *sid, const WCHAR *full_name, IPackage **out )
{
    BYTE hash[APPX_BLOCK_MAP_HASH_SIZE];
    struct package *impl;
    LONG error;
    UINT i;

    *out = NULL;
    if (wcslen( full_name ) >= APPX_FULL_NAME_SIZE) return HRESULT_FROM_WIN32( ERROR_INVALID_DATA );
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IPackage_iface.lpVtbl = &package_vtbl;
    impl->IPackage2_iface.lpVtbl = &package2_vtbl;
    impl->IPackage3_iface.lpVtbl = &package3_vtbl;
    impl->IPackage4_iface.lpVtbl = &package4_vtbl;
    impl->ref = 1;
    wcscpy( impl->full_name, full_name );

    error = split_full_name( impl ) && AppxNameFamily( full_name, impl->family_name ) ? ERROR_SUCCESS : ERROR_INVALID_DATA;
    if (!error) error = AppxIndexReadInstallTime( sid, full_name, &impl->install_time );
    for (i = 0; i < STRING_COUNT && !error; i++)
        error = AppxIndexReadString( full_name, string_values[i], &impl->strings[i] );
    if (!error)
    {
        error = AppxIndexReadBlockMapHash( full_name, hash );
        impl->is_signed = !error;
        if (error == ERROR_FILE_NOT_FOUND) error = ERROR_SUCCESS;
    }
    if (error)
    {
        package_destroy( impl );
        return HRESULT_FROM_WIN32( error );
    }
    *out = &impl->IPackage_iface;
    return S_OK;
}
