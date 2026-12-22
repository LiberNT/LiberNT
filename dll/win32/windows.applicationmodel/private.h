/* WinRT Windows.ApplicationModel Implementation
 *
 * Copyright (C) 2023 Mohamad Al-Jaf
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

#ifndef __WINE_WINDOWS_APPLICATIONMODEL_PRIVATE_H
#define __WINE_WINDOWS_APPLICATIONMODEL_PRIVATE_H

#include <stdarg.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winstring.h"

#include "activation.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#include "windows.foundation.h"
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Storage
#define WIDL_using_Windows_ApplicationModel_Core
#include "windows.applicationmodel.h"
#include "windows.applicationmodel.core.h"

typedef struct ICoreApplicationPrivate ICoreApplicationPrivate;
typedef __FIEventHandler_1_Windows__CApplicationModel__CCore__CUnhandledErrorDetectedEventArgs unhandled_error_handler;

typedef struct ICoreApplicationPrivateVtbl
{
    HRESULT (WINAPI *QueryInterface)( ICoreApplicationPrivate *iface, REFIID iid, void **out );
    ULONG (WINAPI *AddRef)( ICoreApplicationPrivate *iface );
    ULONG (WINAPI *Release)( ICoreApplicationPrivate *iface );
    HRESULT (WINAPI *GetIids)( ICoreApplicationPrivate *iface, ULONG *count, IID **iids );
    HRESULT (WINAPI *GetRuntimeClassName)( ICoreApplicationPrivate *iface, HSTRING *name );
    HRESULT (WINAPI *GetTrustLevel)( ICoreApplicationPrivate *iface, TrustLevel *level );
    HRESULT (WINAPI *get_Context)( ICoreApplicationPrivate *iface, IPropertySet **value );
    HRESULT (WINAPI *get_PrivateProperties)( ICoreApplicationPrivate *iface, IPropertySet **value );
    HRESULT (WINAPI *GetWindowFromThreadId)( ICoreApplicationPrivate *iface, UINT32 thread, void **window );
    HRESULT (WINAPI *GetViewFromThreadId)( ICoreApplicationPrivate *iface, UINT32 thread, void **view );
    HRESULT (WINAPI *GetAppDisplayName)( ICoreApplicationPrivate *iface, HSTRING *name );
    HRESULT (WINAPI *add_FinalUnhandledErrorDetected)( ICoreApplicationPrivate *iface, unhandled_error_handler *handler,
                                                       EventRegistrationToken *token );
    HRESULT (WINAPI *remove_FinalUnhandledErrorDetected)( ICoreApplicationPrivate *iface, EventRegistrationToken token );
    HRESULT (WINAPI *GetDispatcherFromHwnd)( ICoreApplicationPrivate *iface, UINT32 window, void **dispatcher );
    HRESULT (WINAPI *IsMainWindowCreated)( ICoreApplicationPrivate *iface, BOOLEAN *created );
    HRESULT (WINAPI *GetComponentSiteFromSiteId)( ICoreApplicationPrivate *iface, GUID id, IInspectable **site );
    HRESULT (WINAPI *GetCurrentView)( ICoreApplicationPrivate *iface, UINT32 options, ICoreApplicationView **view );
    HRESULT (WINAPI *GetHwndFromViewOnASTA)( ICoreApplicationPrivate *iface, ICoreApplicationView *view, UINT32 *window );
    HRESULT (WINAPI *GetComponentSiteByViewInstanceId)( ICoreApplicationPrivate *iface, UINT32 id, IInspectable **site );
} ICoreApplicationPrivateVtbl;

struct ICoreApplicationPrivate
{
    const ICoreApplicationPrivateVtbl *lpVtbl;
};

extern const GUID IID_ICoreApplicationPrivate;

extern IActivationFactory *package_factory;
extern IActivationFactory *design_mode_factory;
extern IActivationFactory *core_application_factory;

#define DEFINE_IINSPECTABLE_( pfx, iface_type, impl_type, impl_from, iface_mem, expr )             \
    static inline impl_type *impl_from( iface_type *iface )                                        \
    {                                                                                              \
        return CONTAINING_RECORD( iface, impl_type, iface_mem );                                   \
    }                                                                                              \
    static HRESULT WINAPI pfx##_QueryInterface( iface_type *iface, REFIID iid, void **out )        \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_QueryInterface( (IInspectable *)(expr), iid, out );                    \
    }                                                                                              \
    static ULONG WINAPI pfx##_AddRef( iface_type *iface )                                          \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_AddRef( (IInspectable *)(expr) );                                      \
    }                                                                                              \
    static ULONG WINAPI pfx##_Release( iface_type *iface )                                         \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_Release( (IInspectable *)(expr) );                                     \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetIids( iface_type *iface, ULONG *iid_count, IID **iids )         \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_GetIids( (IInspectable *)(expr), iid_count, iids );                    \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetRuntimeClassName( iface_type *iface, HSTRING *class_name )      \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_GetRuntimeClassName( (IInspectable *)(expr), class_name );             \
    }                                                                                              \
    static HRESULT WINAPI pfx##_GetTrustLevel( iface_type *iface, TrustLevel *trust_level )        \
    {                                                                                              \
        impl_type *impl = impl_from( iface );                                                      \
        return IInspectable_GetTrustLevel( (IInspectable *)(expr), trust_level );                  \
    }
#define DEFINE_IINSPECTABLE( pfx, iface_type, impl_type, base_iface )                              \
    DEFINE_IINSPECTABLE_( pfx, iface_type, impl_type, impl_from_##iface_type, iface_type##_iface, &impl->base_iface )

#endif
