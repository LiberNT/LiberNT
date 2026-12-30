/*
 * PROJECT:     LiberNT COM runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Runtime error objects and the error state of a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WINOLEAUTAPI

#include "oleauto.h"
#include "initguid.h"
#include "roerrorapi.h"
#include "winstring.h"

#include "combase_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ole);

#define MAX_ERROR_MESSAGE 512

DEFINE_GUID(IID_ILanguageExceptionErrorInfo, 0x04a2dbf3, 0xdf83, 0x116c, 0x09, 0x46, 0x08, 0x12, 0xab, 0xf6, 0xe0, 0x7d);

struct ILanguageExceptionErrorInfo
{
    const struct ILanguageExceptionErrorInfoVtbl *lpVtbl;
};

static LONG error_reporting_flags = RO_ERROR_REPORTING_USESETERRORINFO;

struct restricted_error
{
    IRestrictedErrorInfo IRestrictedErrorInfo_iface;
    IErrorInfo IErrorInfo_iface;
    ILanguageExceptionErrorInfo ILanguageExceptionErrorInfo_iface;
    LONG ref;
    HRESULT error;
    BSTR description;
    BSTR restricted_description;
    IUnknown *exception;
};

static struct restricted_error *impl_from_IRestrictedErrorInfo(IRestrictedErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, struct restricted_error, IRestrictedErrorInfo_iface);
}

static struct restricted_error *restricted_from_IErrorInfo(IErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, struct restricted_error, IErrorInfo_iface);
}

static struct restricted_error *impl_from_ILanguageExceptionErrorInfo(ILanguageExceptionErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, struct restricted_error, ILanguageExceptionErrorInfo_iface);
}

static HRESULT WINAPI restricted_QueryInterface(IRestrictedErrorInfo *iface, REFIID iid, void **out)
{
    struct restricted_error *error = impl_from_IRestrictedErrorInfo(iface);

    if (!out)
        return E_POINTER;

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IRestrictedErrorInfo) ||
        IsEqualGUID(iid, &IID_IAgileObject))
    {
        *out = &error->IRestrictedErrorInfo_iface;
    }
    else if (IsEqualGUID(iid, &IID_IErrorInfo))
    {
        *out = &error->IErrorInfo_iface;
    }
    else if (IsEqualGUID(iid, &IID_ILanguageExceptionErrorInfo))
    {
        *out = &error->ILanguageExceptionErrorInfo_iface;
    }
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }

    IRestrictedErrorInfo_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI restricted_AddRef(IRestrictedErrorInfo *iface)
{
    return InterlockedIncrement(&impl_from_IRestrictedErrorInfo(iface)->ref);
}

static ULONG WINAPI restricted_Release(IRestrictedErrorInfo *iface)
{
    struct restricted_error *error = impl_from_IRestrictedErrorInfo(iface);
    ULONG ref = InterlockedDecrement(&error->ref);

    if (!ref)
    {
        if (error->exception)
            IUnknown_Release(error->exception);
        SysFreeString(error->description);
        SysFreeString(error->restricted_description);
        free(error);
    }
    return ref;
}

static HRESULT copy_text(const BSTR text, BSTR *out)
{
    *out = NULL;
    if (!text)
        return S_OK;
    return (*out = SysAllocStringLen(text, SysStringLen(text))) ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI restricted_GetErrorDetails(IRestrictedErrorInfo *iface, BSTR *description, HRESULT *code,
                                                 BSTR *restricted_description, BSTR *sid)
{
    struct restricted_error *error = impl_from_IRestrictedErrorInfo(iface);
    HRESULT hr;

    if (!description || !code || !restricted_description || !sid)
        return E_INVALIDARG;

    *code = error->error;
    *sid = NULL;
    *restricted_description = NULL;
    if (FAILED(hr = copy_text(error->description, description)))
        return hr;
    if (FAILED(hr = copy_text(error->restricted_description, restricted_description)))
    {
        SysFreeString(*description);
        *description = NULL;
    }
    return hr;
}

static HRESULT WINAPI restricted_GetReference(IRestrictedErrorInfo *iface, BSTR *reference)
{
    if (!reference)
        return E_INVALIDARG;
    *reference = NULL;
    return S_OK;
}

static const IRestrictedErrorInfoVtbl restricted_vtbl =
{
    restricted_QueryInterface,
    restricted_AddRef,
    restricted_Release,
    restricted_GetErrorDetails,
    restricted_GetReference,
};

static HRESULT WINAPI restricted_info_QueryInterface(IErrorInfo *iface, REFIID iid, void **out)
{
    return restricted_QueryInterface(&restricted_from_IErrorInfo(iface)->IRestrictedErrorInfo_iface, iid, out);
}

static ULONG WINAPI restricted_info_AddRef(IErrorInfo *iface)
{
    return restricted_AddRef(&restricted_from_IErrorInfo(iface)->IRestrictedErrorInfo_iface);
}

static ULONG WINAPI restricted_info_Release(IErrorInfo *iface)
{
    return restricted_Release(&restricted_from_IErrorInfo(iface)->IRestrictedErrorInfo_iface);
}

static HRESULT WINAPI restricted_info_GetGUID(IErrorInfo *iface, GUID *guid)
{
    if (!guid)
        return E_INVALIDARG;
    *guid = GUID_NULL;
    return S_OK;
}

static HRESULT WINAPI restricted_info_GetSource(IErrorInfo *iface, BSTR *source)
{
    if (!source)
        return E_INVALIDARG;
    *source = NULL;
    return S_OK;
}

static HRESULT WINAPI restricted_info_GetDescription(IErrorInfo *iface, BSTR *description)
{
    if (!description)
        return E_INVALIDARG;
    return copy_text(restricted_from_IErrorInfo(iface)->description, description);
}

static HRESULT WINAPI restricted_info_GetHelpFile(IErrorInfo *iface, BSTR *file)
{
    if (!file)
        return E_INVALIDARG;
    *file = NULL;
    return S_OK;
}

static HRESULT WINAPI restricted_info_GetHelpContext(IErrorInfo *iface, DWORD *context)
{
    if (!context)
        return E_INVALIDARG;
    *context = 0;
    return S_OK;
}

static const IErrorInfoVtbl restricted_info_vtbl =
{
    restricted_info_QueryInterface,
    restricted_info_AddRef,
    restricted_info_Release,
    restricted_info_GetGUID,
    restricted_info_GetSource,
    restricted_info_GetDescription,
    restricted_info_GetHelpFile,
    restricted_info_GetHelpContext,
};

static HRESULT WINAPI language_error_QueryInterface(ILanguageExceptionErrorInfo *iface, const IID *const iid, void **out)
{
    return restricted_QueryInterface(&impl_from_ILanguageExceptionErrorInfo(iface)->IRestrictedErrorInfo_iface, iid, out);
}

static ULONG WINAPI language_error_AddRef(ILanguageExceptionErrorInfo *iface)
{
    return restricted_AddRef(&impl_from_ILanguageExceptionErrorInfo(iface)->IRestrictedErrorInfo_iface);
}

static ULONG WINAPI language_error_Release(ILanguageExceptionErrorInfo *iface)
{
    return restricted_Release(&impl_from_ILanguageExceptionErrorInfo(iface)->IRestrictedErrorInfo_iface);
}

static HRESULT WINAPI language_error_GetLanguageException(ILanguageExceptionErrorInfo *iface, IUnknown **exception)
{
    struct restricted_error *error = impl_from_ILanguageExceptionErrorInfo(iface);

    if (!exception)
        return E_INVALIDARG;
    if ((*exception = error->exception))
        IUnknown_AddRef(*exception);
    return S_OK;
}

static const struct ILanguageExceptionErrorInfoVtbl language_error_vtbl =
{
    language_error_QueryInterface,
    language_error_AddRef,
    language_error_Release,
    language_error_GetLanguageException,
};

static BSTR get_system_message(HRESULT code)
{
    WCHAR buffer[MAX_ERROR_MESSAGE];
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0,
                                  buffer, ARRAY_SIZE(buffer), NULL);

    if (!length)
        return SysAllocString(L"The text associated with this error code could not be found.\r\n");
    return SysAllocStringLen(buffer, length);
}

static struct restricted_error *create_error(HRESULT code, const WCHAR *message, UINT32 length, IUnknown *exception)
{
    struct restricted_error *error = calloc(1, sizeof(*error));

    if (!error)
        return NULL;

    error->IRestrictedErrorInfo_iface.lpVtbl = &restricted_vtbl;
    error->IErrorInfo_iface.lpVtbl = &restricted_info_vtbl;
    error->ILanguageExceptionErrorInfo_iface.lpVtbl = &language_error_vtbl;
    error->ref = 1;
    error->error = code;
    error->description = get_system_message(code);
    if (length > MAX_ERROR_MESSAGE)
        length = MAX_ERROR_MESSAGE;
    if (message && length)
        error->restricted_description = SysAllocStringLen(message, length);
    else if (error->description)
        error->restricted_description = SysAllocString(error->description);
    if ((error->exception = exception))
        IUnknown_AddRef(exception);

    if (!error->description || !error->restricted_description)
    {
        IRestrictedErrorInfo_Release(&error->IRestrictedErrorInfo_iface);
        return NULL;
    }
    return error;
}

static struct restricted_error *get_thread_error(struct tlsdata *tlsdata)
{
    if (!tlsdata->errorinfo || tlsdata->errorinfo->lpVtbl != &restricted_info_vtbl)
        return NULL;
    return restricted_from_IErrorInfo(tlsdata->errorinfo);
}

static BOOL originate(HRESULT code, const WCHAR *message, UINT32 length, IUnknown *exception)
{
    LONG flags = ReadNoFence(&error_reporting_flags);
    struct restricted_error *error;

    if (SUCCEEDED(code))
        return FALSE;
    if (!(flags & RO_ERROR_REPORTING_USESETERRORINFO) || (flags & RO_ERROR_REPORTING_SUPPRESSSETERRORINFO))
        return TRUE;

    if (!(error = create_error(code, message, length, exception)))
        return FALSE;
    SetErrorInfo(0, &error->IErrorInfo_iface);
    IRestrictedErrorInfo_Release(&error->IRestrictedErrorInfo_iface);
    return TRUE;
}

static UINT32 message_length(const WCHAR *message, UINT32 max_length)
{
    if (!message)
        return 0;
    return wcsnlen(message, max_length && max_length < MAX_ERROR_MESSAGE ? max_length : MAX_ERROR_MESSAGE);
}

/***********************************************************************
 *      GetRestrictedErrorInfo (combase.@)
 */
HRESULT WINAPI GetRestrictedErrorInfo(IRestrictedErrorInfo **info)
{
    struct restricted_error *error;
    struct tlsdata *tlsdata;
    HRESULT hr;

    TRACE("%p.\n", info);

    if (!info)
        return E_INVALIDARG;
    *info = NULL;
    if (FAILED(hr = com_get_tlsdata(&tlsdata)))
        return hr;
    if (!(error = get_thread_error(tlsdata)))
        return S_FALSE;

    tlsdata->errorinfo = NULL;
    *info = &error->IRestrictedErrorInfo_iface;
    return S_OK;
}

/***********************************************************************
 *      SetRestrictedErrorInfo (combase.@)
 */
HRESULT WINAPI SetRestrictedErrorInfo(IRestrictedErrorInfo *info)
{
    IErrorInfo *error_info;
    HRESULT hr;

    TRACE("%p.\n", info);

    if (!info)
        return SetErrorInfo(0, NULL);
    if (FAILED(hr = IRestrictedErrorInfo_QueryInterface(info, &IID_IErrorInfo, (void **)&error_info)))
        return hr;
    hr = SetErrorInfo(0, error_info);
    IErrorInfo_Release(error_info);
    return hr;
}

/***********************************************************************
 *      RoCaptureErrorContext (combase.@)
 */
HRESULT WINAPI RoCaptureErrorContext(HRESULT code)
{
    struct restricted_error *error;
    struct tlsdata *tlsdata;
    HRESULT hr;

    TRACE("%#lx.\n", code);

    if (SUCCEEDED(code))
        return E_INVALIDARG;
    if (FAILED(hr = com_get_tlsdata(&tlsdata)))
        return hr;

    if (tlsdata->errorinfo && (!(error = get_thread_error(tlsdata)) || error->error == code))
        return S_OK;

    if (!(error = create_error(code, NULL, 0, NULL)))
        return E_OUTOFMEMORY;
    hr = SetErrorInfo(0, &error->IErrorInfo_iface);
    IRestrictedErrorInfo_Release(&error->IRestrictedErrorInfo_iface);
    return hr;
}

/***********************************************************************
 *      RoClearError (combase.@)
 */
void WINAPI RoClearError(void)
{
    TRACE("().\n");

    SetErrorInfo(0, NULL);
}

/***********************************************************************
 *      RoGetMatchingRestrictedErrorInfo (combase.@)
 */
HRESULT WINAPI RoGetMatchingRestrictedErrorInfo(HRESULT code, IRestrictedErrorInfo **info)
{
    struct restricted_error *error;
    struct tlsdata *tlsdata;
    HRESULT hr;

    TRACE("%#lx, %p.\n", code, info);

    if (!info)
        return E_INVALIDARG;
    *info = NULL;
    if (SUCCEEDED(code))
        return E_INVALIDARG;
    if (FAILED(hr = com_get_tlsdata(&tlsdata)))
        return hr;

    if ((error = get_thread_error(tlsdata)) && error->error == code)
    {
        tlsdata->errorinfo = NULL;
    }
    else
    {
        SetErrorInfo(0, NULL);
        if (!(error = create_error(code, NULL, 0, NULL)))
            return E_OUTOFMEMORY;
    }
    *info = &error->IRestrictedErrorInfo_iface;
    return S_OK;
}

/***********************************************************************
 *      RoOriginateLanguageException (combase.@)
 */
BOOL WINAPI RoOriginateLanguageException(HRESULT code, HSTRING message, IUnknown *exception)
{
    UINT32 length;
    const WCHAR *text = WindowsGetStringRawBuffer(message, &length);

    TRACE("%#lx, %s, %p.\n", code, debugstr_hstring(message), exception);

    return originate(code, text, length, exception);
}

/***********************************************************************
 *      RoOriginateError (combase.@)
 */
BOOL WINAPI RoOriginateError(HRESULT code, HSTRING message)
{
    return RoOriginateLanguageException(code, message, NULL);
}

/***********************************************************************
 *      RoOriginateErrorW (combase.@)
 */
BOOL WINAPI RoOriginateErrorW(HRESULT code, UINT max_len, const WCHAR *message)
{
    TRACE("%#lx, %u, %s.\n", code, max_len, debugstr_w(message));

    return originate(code, message, message_length(message, max_len), NULL);
}

/***********************************************************************
 *      RoTransformError (combase.@)
 */
BOOL WINAPI RoTransformError(HRESULT old_error, HRESULT new_error, HSTRING message)
{
    TRACE("%#lx, %#lx, %s.\n", old_error, new_error, debugstr_hstring(message));

    if (old_error == new_error)
        return FALSE;
    return RoOriginateError(new_error, message);
}

/***********************************************************************
 *      RoTransformErrorW (combase.@)
 */
BOOL WINAPI RoTransformErrorW(HRESULT old_error, HRESULT new_error, UINT max_len, const WCHAR *message)
{
    TRACE("%#lx, %#lx, %u, %s.\n", old_error, new_error, max_len, debugstr_w(message));

    if (old_error == new_error)
        return FALSE;
    return RoOriginateErrorW(new_error, max_len, message);
}

/***********************************************************************
 *      RoSetErrorReportingFlags (combase.@)
 */
HRESULT WINAPI RoSetErrorReportingFlags(UINT32 flags)
{
    TRACE("%#x.\n", flags);

    InterlockedExchange(&error_reporting_flags, flags);
    return S_OK;
}

/***********************************************************************
 *      RoGetErrorReportingFlags (combase.@)
 */
HRESULT WINAPI RoGetErrorReportingFlags(UINT32 *flags)
{
    TRACE("%p.\n", flags);

    if (!flags)
        return E_POINTER;
    *flags = ReadNoFence(&error_reporting_flags);
    return S_OK;
}
