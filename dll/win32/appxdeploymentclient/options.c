/*
 * PROJECT:     LiberNT Windows.Management.Deployment
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AddPackageOptions runtime class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

#include "private.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(appx);

enum add_package_flag
{
    FLAG_DEVELOPER_MODE,
    FLAG_FORCE_APP_SHUTDOWN,
    FLAG_FORCE_TARGET_APP_SHUTDOWN,
    FLAG_FORCE_UPDATE_FROM_ANY_VERSION,
    FLAG_INSTALL_ALL_RESOURCES,
    FLAG_REQUIRED_CONTENT_GROUP_ONLY,
    FLAG_RETAIN_FILES_ON_FAILURE,
    FLAG_STAGE_IN_PLACE,
    FLAG_ALLOW_UNSIGNED,
    FLAG_DEFER_REGISTRATION,
    FLAG_COUNT
};

struct add_package_options
{
    IAddPackageOptions IAddPackageOptions_iface;
    LONG ref;
    SRWLOCK lock;
    IVector_IInspectable *dependency_uris;
    IVector_IInspectable *optional_uris;
    IVector_IInspectable *related_uris;
    IVector_HSTRING *optional_family_names;
    IPackageVolume *target_volume;
    IUriRuntimeClass *external_location;
    StubPackageOption stub_option;
    boolean flags[FLAG_COUNT];
};

static const struct vector_iids uri_vector_iids =
{
    .iterable = &IID_IIterable_Uri,
    .iterator = &IID_IIterator_Uri,
    .vector = &IID_IVector_Uri,
    .view = &IID_IVectorView_Uri,
};

static inline struct add_package_options *impl_from_IAddPackageOptions( IAddPackageOptions *iface )
{
    return CONTAINING_RECORD( iface, struct add_package_options, IAddPackageOptions_iface );
}

static void options_free_vectors( struct add_package_options *impl )
{
    if (impl->dependency_uris) IVector_IInspectable_Release( impl->dependency_uris );
    if (impl->optional_uris) IVector_IInspectable_Release( impl->optional_uris );
    if (impl->related_uris) IVector_IInspectable_Release( impl->related_uris );
    if (impl->optional_family_names) IVector_HSTRING_Release( impl->optional_family_names );
}

static HRESULT WINAPI options_QueryInterface( IAddPackageOptions *iface, REFIID iid, void **out )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IAddPackageOptions ))
    {
        *out = &impl->IAddPackageOptions_iface;
        IInspectable_AddRef( *out );
        return S_OK;
    }

    /* TODO: IAddPackageOptions2 (ExpectedDigests, LimitToExistingPackages) */
    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI options_AddRef( IAddPackageOptions *iface )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );

    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI options_Release( IAddPackageOptions *iface )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );
    assert( ref != ~0u );
    if (!ref)
    {
        options_free_vectors( impl );
        if (impl->target_volume) IPackageVolume_Release( impl->target_volume );
        if (impl->external_location) IUriRuntimeClass_Release( impl->external_location );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI options_GetIids( IAddPackageOptions *iface, ULONG *iid_count, IID **iids )
{
    FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );
    return E_NOTIMPL;
}

static HRESULT WINAPI options_GetRuntimeClassName( IAddPackageOptions *iface, HSTRING *class_name )
{
    const WCHAR *name = RuntimeClass_Windows_Management_Deployment_AddPackageOptions;

    TRACE( "iface %p, class_name %p.\n", iface, class_name );
    return WindowsCreateString( name, wcslen( name ), class_name );
}

static HRESULT WINAPI options_GetTrustLevel( IAddPackageOptions *iface, TrustLevel *trust_level )
{
    TRACE( "iface %p, trust_level %p.\n", iface, trust_level );
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT get_vector( IVector_IInspectable *vector, void **value )
{
    if (!value) return E_POINTER;
    IVector_IInspectable_AddRef( vector );
    *value = vector;
    return S_OK;
}

static HRESULT WINAPI options_get_DependencyPackageUris( IAddPackageOptions *iface, IVector_Uri **value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_vector( impl_from_IAddPackageOptions( iface )->dependency_uris, (void **)value );
}

static HRESULT WINAPI options_get_TargetVolume( IAddPackageOptions *iface, IPackageVolume **value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if ((*value = impl->target_volume)) IPackageVolume_AddRef( *value );
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT WINAPI options_put_TargetVolume( IAddPackageOptions *iface, IPackageVolume *value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );
    IPackageVolume *old;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (value) IPackageVolume_AddRef( value );
    AcquireSRWLockExclusive( &impl->lock );
    old = impl->target_volume;
    impl->target_volume = value;
    ReleaseSRWLockExclusive( &impl->lock );
    if (old) IPackageVolume_Release( old );
    return S_OK;
}

static HRESULT WINAPI options_get_OptionalPackageFamilyNames( IAddPackageOptions *iface, IVector_HSTRING **value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    IVector_HSTRING_AddRef( impl->optional_family_names );
    *value = impl->optional_family_names;
    return S_OK;
}

static HRESULT WINAPI options_get_OptionalPackageUris( IAddPackageOptions *iface, IVector_Uri **value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_vector( impl_from_IAddPackageOptions( iface )->optional_uris, (void **)value );
}

static HRESULT WINAPI options_get_RelatedPackageUris( IAddPackageOptions *iface, IVector_Uri **value )
{
    TRACE( "iface %p, value %p.\n", iface, value );
    return get_vector( impl_from_IAddPackageOptions( iface )->related_uris, (void **)value );
}

static HRESULT WINAPI options_get_ExternalLocationUri( IAddPackageOptions *iface, IUriRuntimeClass **value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if ((*value = impl->external_location)) IUriRuntimeClass_AddRef( *value );
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT WINAPI options_put_ExternalLocationUri( IAddPackageOptions *iface, IUriRuntimeClass *value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );
    IUriRuntimeClass *old;

    TRACE( "iface %p, value %p.\n", iface, value );

    if (value) IUriRuntimeClass_AddRef( value );
    AcquireSRWLockExclusive( &impl->lock );
    old = impl->external_location;
    impl->external_location = value;
    ReleaseSRWLockExclusive( &impl->lock );
    if (old) IUriRuntimeClass_Release( old );
    return S_OK;
}

static HRESULT WINAPI options_get_StubPackageOption( IAddPackageOptions *iface, StubPackageOption *value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    *value = impl->stub_option;
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT WINAPI options_put_StubPackageOption( IAddPackageOptions *iface, StubPackageOption value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    TRACE( "iface %p, value %d.\n", iface, value );

    AcquireSRWLockExclusive( &impl->lock );
    impl->stub_option = value;
    ReleaseSRWLockExclusive( &impl->lock );
    return S_OK;
}

static HRESULT get_flag( IAddPackageOptions *iface, enum add_package_flag flag, boolean *value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    assert( flag < FLAG_COUNT );
    if (!value) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    *value = impl->flags[flag];
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT put_flag( IAddPackageOptions *iface, enum add_package_flag flag, boolean value )
{
    struct add_package_options *impl = impl_from_IAddPackageOptions( iface );

    assert( flag < FLAG_COUNT );
    AcquireSRWLockExclusive( &impl->lock );
    impl->flags[flag] = value;
    ReleaseSRWLockExclusive( &impl->lock );
    return S_OK;
}

#define DEFINE_FLAG_PROPERTY( name, flag )                                                         \
    static HRESULT WINAPI options_get_##name( IAddPackageOptions *iface, boolean *value )          \
    {                                                                                              \
        TRACE( "iface %p, value %p.\n", iface, value );                                            \
        return get_flag( iface, flag, value );                                                     \
    }                                                                                              \
    static HRESULT WINAPI options_put_##name( IAddPackageOptions *iface, boolean value )           \
    {                                                                                              \
        TRACE( "iface %p, value %d.\n", iface, value );                                            \
        return put_flag( iface, flag, value );                                                     \
    }

DEFINE_FLAG_PROPERTY( DeveloperMode, FLAG_DEVELOPER_MODE )
DEFINE_FLAG_PROPERTY( ForceAppShutdown, FLAG_FORCE_APP_SHUTDOWN )
DEFINE_FLAG_PROPERTY( ForceTargetAppShutdown, FLAG_FORCE_TARGET_APP_SHUTDOWN )
DEFINE_FLAG_PROPERTY( ForceUpdateFromAnyVersion, FLAG_FORCE_UPDATE_FROM_ANY_VERSION )
DEFINE_FLAG_PROPERTY( InstallAllResources, FLAG_INSTALL_ALL_RESOURCES )
DEFINE_FLAG_PROPERTY( RequiredContentGroupOnly, FLAG_REQUIRED_CONTENT_GROUP_ONLY )
DEFINE_FLAG_PROPERTY( RetainFilesOnFailure, FLAG_RETAIN_FILES_ON_FAILURE )
DEFINE_FLAG_PROPERTY( StageInPlace, FLAG_STAGE_IN_PLACE )
DEFINE_FLAG_PROPERTY( AllowUnsigned, FLAG_ALLOW_UNSIGNED )
DEFINE_FLAG_PROPERTY( DeferRegistrationWhenPackagesAreInUse, FLAG_DEFER_REGISTRATION )

static const struct IAddPackageOptionsVtbl options_vtbl =
{
    options_QueryInterface,
    options_AddRef,
    options_Release,
    /* IInspectable methods */
    options_GetIids,
    options_GetRuntimeClassName,
    options_GetTrustLevel,
    /* IAddPackageOptions methods */
    options_get_DependencyPackageUris,
    options_get_TargetVolume,
    options_put_TargetVolume,
    options_get_OptionalPackageFamilyNames,
    options_get_OptionalPackageUris,
    options_get_RelatedPackageUris,
    options_get_ExternalLocationUri,
    options_put_ExternalLocationUri,
    options_get_StubPackageOption,
    options_put_StubPackageOption,
    options_get_DeveloperMode,
    options_put_DeveloperMode,
    options_get_ForceAppShutdown,
    options_put_ForceAppShutdown,
    options_get_ForceTargetAppShutdown,
    options_put_ForceTargetAppShutdown,
    options_get_ForceUpdateFromAnyVersion,
    options_put_ForceUpdateFromAnyVersion,
    options_get_InstallAllResources,
    options_put_InstallAllResources,
    options_get_RequiredContentGroupOnly,
    options_put_RequiredContentGroupOnly,
    options_get_RetainFilesOnFailure,
    options_put_RetainFilesOnFailure,
    options_get_StageInPlace,
    options_put_StageInPlace,
    options_get_AllowUnsigned,
    options_put_AllowUnsigned,
    options_get_DeferRegistrationWhenPackagesAreInUse,
    options_put_DeferRegistrationWhenPackagesAreInUse,
};

static HRESULT WINAPI factory_QueryInterface( IActivationFactory *iface, REFIID iid, void **out )
{
    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IActivationFactory ))
    {
        *out = iface;
        IActivationFactory_AddRef( iface );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef( IActivationFactory *iface )
{
    return 2;
}

static ULONG WINAPI factory_Release( IActivationFactory *iface )
{
    return 1;
}

static HRESULT WINAPI factory_GetIids( IActivationFactory *iface, ULONG *iid_count, IID **iids )
{
    FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );
    return E_NOTIMPL;
}

static HRESULT WINAPI factory_GetRuntimeClassName( IActivationFactory *iface, HSTRING *class_name )
{
    FIXME( "iface %p, class_name %p stub!\n", iface, class_name );
    return E_NOTIMPL;
}

static HRESULT WINAPI factory_GetTrustLevel( IActivationFactory *iface, TrustLevel *trust_level )
{
    FIXME( "iface %p, trust_level %p stub!\n", iface, trust_level );
    return E_NOTIMPL;
}

static HRESULT WINAPI factory_ActivateInstance( IActivationFactory *iface, IInspectable **instance )
{
    struct add_package_options *impl;
    HRESULT hr;

    TRACE( "iface %p, instance %p.\n", iface, instance );

    if (!instance) return E_POINTER;
    *instance = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IAddPackageOptions_iface.lpVtbl = &options_vtbl;
    impl->ref = 1;
    impl->stub_option = StubPackageOption_Default;
    InitializeSRWLock( &impl->lock );

    if (FAILED(hr = vector_inspectable_create( &uri_vector_iids, &impl->dependency_uris )) ||
        FAILED(hr = vector_inspectable_create( &uri_vector_iids, &impl->optional_uris )) ||
        FAILED(hr = vector_inspectable_create( &uri_vector_iids, &impl->related_uris )) ||
        FAILED(hr = vector_hstring_create( &impl->optional_family_names )))
    {
        options_free_vectors( impl );
        free( impl );
        return hr;
    }

    *instance = (IInspectable *)&impl->IAddPackageOptions_iface;
    return S_OK;
}

static const struct IActivationFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    /* IInspectable methods */
    factory_GetIids,
    factory_GetRuntimeClassName,
    factory_GetTrustLevel,
    /* IActivationFactory methods */
    factory_ActivateInstance,
};

static IActivationFactory add_package_options_statics = { &factory_vtbl };

IActivationFactory *add_package_options_factory = &add_package_options_statics;
