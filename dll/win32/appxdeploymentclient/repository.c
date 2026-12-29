/*
 * PROJECT:     LiberNT Windows.Management.Deployment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lookups in the package index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

#include "private.h"
#include "sddl.h"
#include "appxindex.h"

static const struct vector_iids package_vector_iids =
{
    .iterable = &IID_IIterable_Package,
    .iterator = &IID_IIterator_Package,
    .vector = &IID_IVector_Package,
    .view = &IID_IVectorView_Package,
    .vector_name = L"Windows.Foundation.Collections.IVector`1<Windows.ApplicationModel.Package>",
    .iterator_name = L"Windows.Foundation.Collections.IIterator`1<Windows.ApplicationModel.Package>",
};

HRESULT package_vector_create( IVector_IInspectable **out )
{
    return vector_inspectable_create( &package_vector_iids, out );
}

static HRESULT check_administrator(void)
{
    SID_IDENTIFIER_AUTHORITY authority = {SECURITY_NT_AUTHORITY};
    BOOL member = FALSE;
    PSID admins;

    if (!AllocateAndInitializeSid( &authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                   0, 0, 0, 0, 0, 0, &admins ))
        return HRESULT_FROM_WIN32( GetLastError() );
    if (!CheckTokenMembership( NULL, admins, &member )) member = FALSE;
    FreeSid( admins );
    return member ? S_OK : E_ACCESSDENIED;
}

/* An empty string is the calling user; any other user takes an administrator */
static HRESULT resolve_user( HSTRING sid, WCHAR user[APPX_INDEX_NAME_SIZE] )
{
    WCHAR *text;
    PSID binary;
    BOOL same;
    LONG error;

    if ((error = AppxIndexCurrentUser( user ))) return HRESULT_FROM_WIN32( error );
    if (WindowsIsStringEmpty( sid )) return S_OK;

    if (!ConvertStringSidToSidW( WindowsGetStringRawBuffer( sid, NULL ), &binary )) return HRESULT_FROM_WIN32( GetLastError() );
    if (!ConvertSidToStringSidW( binary, &text ))
    {
        error = GetLastError();
        LocalFree( binary );
        return HRESULT_FROM_WIN32( error );
    }
    LocalFree( binary );
    assert( wcslen( text ) < APPX_INDEX_NAME_SIZE );
    same = !wcscmp( text, user );
    wcscpy( user, text );
    LocalFree( text );
    return same ? S_OK : check_administrator();
}

static BOOL matches( HSTRING wanted, const WCHAR *text, UINT32 length )
{
    UINT32 wanted_length;
    const WCHAR *buffer = WindowsGetStringRawBuffer( wanted, &wanted_length );

    return !wanted_length || (wanted_length == length && CompareStringOrdinal( buffer, length, text, length, TRUE ) == CSTR_EQUAL);
}

static BOOL name_matches( const struct package_filter *filter, const WCHAR *full_name )
{
    WCHAR family[APPX_FAMILY_NAME_SIZE];

    return AppxNameFamily( full_name, family ) && matches( filter->full_name, full_name, wcslen( full_name ) ) &&
           matches( filter->family_name, family, wcslen( family ) ) &&
           matches( filter->name, full_name, wcschr( full_name, '_' ) - full_name );
}

static HRESULT add_packages_of_user( const WCHAR *sid, const struct package_filter *filter, IVector_IInspectable *vector )
{
    APPX_NAME_LIST *names;
    IPackage *package;
    HRESULT hr = S_OK;
    LONG error;
    ULONG i;

    /* The index holds main packages only */
    if (!(filter->types & PackageTypes_Main)) return S_OK;
    if ((error = AppxIndexListUser( sid, &names ))) return HRESULT_FROM_WIN32( error );
    for (i = 0; i < names->Count && SUCCEEDED(hr); i++)
    {
        if (!name_matches( filter, names->Names[i] )) continue;
        hr = package_create( sid, names->Names[i], &package );
        if (hr == HRESULT_FROM_WIN32( ERROR_FILE_NOT_FOUND ) || hr == HRESULT_FROM_WIN32( ERROR_KEY_DELETED ))
        {
            hr = S_OK;
            continue;
        }
        if (FAILED(hr)) break;
        /* The publisher is part of the family name by a hash that tells upper from lower case */
        if (WindowsIsStringEmpty( filter->publisher ) ||
            !wcscmp( WindowsGetStringRawBuffer( filter->publisher, NULL ), package_get_publisher( package ) ))
            hr = IVector_IInspectable_Append( vector, (IInspectable *)package );
        IPackage_Release( package );
    }
    AppxIndexFree( names );
    return hr;
}

static HRESULT add_packages_of_all_users( const struct package_filter *filter, IVector_IInspectable *vector )
{
    APPX_NAME_LIST *users;
    HRESULT hr = S_OK;
    LONG error;
    ULONG i;

    /* An unpacked package has one user, so no package comes up twice */
    if ((error = AppxIndexListKeys( APPX_INDEX_USERS, &users ))) return HRESULT_FROM_WIN32( error );
    for (i = 0; i < users->Count && SUCCEEDED(hr); i++) hr = add_packages_of_user( users->Names[i], filter, vector );
    AppxIndexFree( users );
    return hr;
}

/* A NULL user stands for all of them */
static HRESULT find_packages( const WCHAR *user, const struct package_filter *filter, IVector_IInspectable **out )
{
    IVector_IInspectable *vector;
    HRESULT hr;

    if (FAILED(hr = package_vector_create( &vector ))) return hr;
    hr = user ? add_packages_of_user( user, filter, vector ) : add_packages_of_all_users( filter, vector );
    if (FAILED(hr)) IVector_IInspectable_Release( vector );
    else *out = vector;
    return hr;
}

static HRESULT return_packages( const WCHAR *user, const struct package_filter *filter, IIterable_Package **packages )
{
    IVector_IInspectable *vector;
    HRESULT hr;

    if (FAILED(hr = find_packages( user, filter, &vector ))) return hr;
    hr = IVector_IInspectable_QueryInterface( vector, &IID_IIterable_Package, (void **)packages );
    IVector_IInspectable_Release( vector );
    return hr;
}

static HRESULT return_package( const WCHAR *user, HSTRING full_name, IPackage **package )
{
    const struct package_filter filter = { .full_name = full_name, .types = PackageTypes_Main };
    IVector_IInspectable *vector;
    UINT32 size;
    HRESULT hr;

    if (FAILED(hr = find_packages( user, &filter, &vector ))) return hr;
    IVector_IInspectable_get_Size( vector, &size );
    assert( size <= 1 );
    if (!size) *package = NULL;
    else hr = IVector_IInspectable_GetAt( vector, 0, (IInspectable **)package );
    IVector_IInspectable_Release( vector );
    return hr;
}

HRESULT find_packages_of_all_users( const struct package_filter *filter, IIterable_Package **packages )
{
    HRESULT hr;

    if (!packages) return E_POINTER;
    if (FAILED(hr = check_administrator())) return hr;
    return return_packages( NULL, filter, packages );
}

HRESULT find_packages_of_user( HSTRING sid, const struct package_filter *filter, IIterable_Package **packages )
{
    WCHAR user[APPX_INDEX_NAME_SIZE];
    HRESULT hr;

    if (!packages) return E_POINTER;
    if (FAILED(hr = resolve_user( sid, user ))) return hr;
    return return_packages( user, filter, packages );
}

HRESULT find_package_of_all_users( HSTRING full_name, IPackage **package )
{
    HRESULT hr;

    if (!package) return E_POINTER;
    if (WindowsIsStringEmpty( full_name )) return E_INVALIDARG;
    if (FAILED(hr = check_administrator())) return hr;
    return return_package( NULL, full_name, package );
}

HRESULT find_package_of_user( HSTRING sid, HSTRING full_name, IPackage **package )
{
    WCHAR user[APPX_INDEX_NAME_SIZE];
    HRESULT hr;

    if (!package) return E_POINTER;
    if (WindowsIsStringEmpty( full_name )) return E_INVALIDARG;
    if (FAILED(hr = resolve_user( sid, user ))) return hr;
    return return_package( user, full_name, package );
}
