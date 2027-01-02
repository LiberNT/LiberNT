/*
 * PROJECT:     LiberNT Application Resolver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application user model IDs of processes (IApplicationResolver)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <assert.h>
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <appmodel.h>
#include <initguid.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(appresolver);

DEFINE_GUID(CLSID_ApplicationResolver, 0x660b90c8, 0x73a9, 0x4b58, 0x8c, 0xae, 0x35, 0x5b, 0x7f, 0x55, 0x34, 0x1b);
DEFINE_GUID(IID_IApplicationResolver, 0xde25675a, 0x72de, 0x44b4, 0x93, 0x73, 0x05, 0x17, 0x04, 0x50, 0xc1, 0x40);

typedef struct IApplicationResolver IApplicationResolver;

typedef struct IApplicationResolverVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IApplicationResolver *This, REFIID riid, void **ppv);
    ULONG (STDMETHODCALLTYPE *AddRef)(IApplicationResolver *This);
    ULONG (STDMETHODCALLTYPE *Release)(IApplicationResolver *This);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcut)(IApplicationResolver *This, IShellItem *psi, PWSTR *ppszAppID);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcutObject)(IApplicationResolver *This, IShellLinkW *psl,
                                                           IShellItem *psi, PWSTR *ppszAppID);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForWindow)(IApplicationResolver *This, HWND hwnd, PWSTR *ppszAppID,
                                                   BOOL *pfPinningPrevented, BOOL *pfExplicitAppID,
                                                   BOOL *pfEmbeddedShortcutValid);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForProcess)(IApplicationResolver *This, DWORD dwProcessID, PWSTR *ppszAppID,
                                                    BOOL *pfPinningPrevented, BOOL *pfExplicitAppID,
                                                    BOOL *pfEmbeddedShortcutValid);
    HRESULT (STDMETHODCALLTYPE *GetShortcutForProcess)(IApplicationResolver *This, DWORD dwProcessID,
                                                       IShellItem **ppsi);
    HRESULT (STDMETHODCALLTYPE *GetBestShortcutForAppID)(IApplicationResolver *This, PCWSTR pszAppID,
                                                         IShellItem **ppsi);
    HRESULT (STDMETHODCALLTYPE *GetBestShortcutAndAppIDForAppPath)(IApplicationResolver *This, PCWSTR pszAppPath,
                                                                   IShellItem **ppsi, PWSTR *ppszAppID);
    HRESULT (STDMETHODCALLTYPE *CanPinApp)(IApplicationResolver *This, IShellItem *psi);
    HRESULT (STDMETHODCALLTYPE *CanPinAppShortcut)(IApplicationResolver *This, IShellLinkW *psl, IShellItem *psi);
    HRESULT (STDMETHODCALLTYPE *GetRelaunchProperties)(IApplicationResolver *This, HWND hwnd, PWSTR *ppszAppID,
                                                       PWSTR *ppszCmdLine, PWSTR *ppszIconResource,
                                                       PWSTR *ppszDisplayNameResource, BOOL *pfPinnable);
    HRESULT (STDMETHODCALLTYPE *GenerateShortcutFromWindowProperties)(IApplicationResolver *This, HWND hwnd,
                                                                      IShellItem **ppsi);
    HRESULT (STDMETHODCALLTYPE *GenerateShortcutFromItemProperties)(IApplicationResolver *This, IShellItem2 *psi2,
                                                                    IShellItem **ppsi);
} IApplicationResolverVtbl;

struct IApplicationResolver
{
    const IApplicationResolverVtbl *lpVtbl;
};

#define IApplicationResolver_QueryInterface(This, riid, ppv) (This)->lpVtbl->QueryInterface(This, riid, ppv)
#define IApplicationResolver_AddRef(This) (This)->lpVtbl->AddRef(This)
#define IApplicationResolver_Release(This) (This)->lpVtbl->Release(This)

typedef struct _APP_RESOLVER
{
    IApplicationResolver IApplicationResolver_iface;
    LONG Ref;
} APP_RESOLVER, *PAPP_RESOLVER;

typedef enum _APP_FOLDER_SOURCE
{
    AppFolderSystem,
    AppFolderSystemX86,
    AppFolderWindows,
    AppFolderKnown
} APP_FOLDER_SOURCE;

typedef struct _APP_FOLDER
{
    APP_FOLDER_SOURCE Source;
    const KNOWNFOLDERID *Folder;
    PCWSTR Guid;
} APP_FOLDER;

static const APP_FOLDER AppFolders[] =
{
    { AppFolderSystem, NULL, L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}" },
    { AppFolderSystemX86, NULL, L"{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}" },
    { AppFolderWindows, NULL, L"{F38BF404-1D43-42F2-9305-67DE0B28FC23}" },
    { AppFolderKnown, &FOLDERID_ProgramFilesX86, L"{7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E}" },
    { AppFolderKnown, &FOLDERID_ProgramFilesX64, L"{6D809377-6AF0-444B-8957-A3773F02200E}" },
};

static inline PAPP_RESOLVER
impl_from_IApplicationResolver(IApplicationResolver *iface)
{
    return CONTAINING_RECORD(iface, APP_RESOLVER, IApplicationResolver_iface);
}

static PWSTR
AppDuplicateString(PCWSTR String, SIZE_T Length)
{
    PWSTR Copy;

    Copy = CoTaskMemAlloc((Length + 1) * sizeof(WCHAR));
    if (!Copy)
        return NULL;
    memcpy(Copy, String, Length * sizeof(WCHAR));
    Copy[Length] = UNICODE_NULL;
    return Copy;
}

static BOOL
AppGetFolderPath(const APP_FOLDER *Folder, WCHAR Path[MAX_PATH])
{
    PWSTR KnownPath;
    UINT Length;

    switch (Folder->Source)
    {
        case AppFolderSystem:
            Length = GetSystemDirectoryW(Path, MAX_PATH);
            return Length && Length < MAX_PATH;

        case AppFolderSystemX86:
            Length = GetSystemWow64DirectoryW(Path, MAX_PATH);
            return Length && Length < MAX_PATH;

        case AppFolderWindows:
            Length = GetSystemWindowsDirectoryW(Path, MAX_PATH);
            return Length && Length < MAX_PATH;

        case AppFolderKnown:
            assert(Folder->Folder);
            if (FAILED(SHGetKnownFolderPath(Folder->Folder, KF_FLAG_DONT_VERIFY, NULL, &KnownPath)))
                return FALSE;
            Length = lstrlenW(KnownPath);
            if (Length >= MAX_PATH)
            {
                CoTaskMemFree(KnownPath);
                return FALSE;
            }
            memcpy(Path, KnownPath, (Length + 1) * sizeof(WCHAR));
            CoTaskMemFree(KnownPath);
            return TRUE;
    }

    assert(FALSE);
    return FALSE;
}

static HRESULT
AppIdFromImagePath(PCWSTR ImagePath, PWSTR *AppId)
{
    const APP_FOLDER *Best = NULL;
    WCHAR Folder[MAX_PATH];
    SIZE_T BestLength = 0;
    SIZE_T ImageLength;
    SIZE_T Length;
    SIZE_T GuidLength;
    PWSTR Result;
    ULONG i;

    ImageLength = lstrlenW(ImagePath);

    for (i = 0; i < ARRAYSIZE(AppFolders); i++)
    {
        if (!AppGetFolderPath(&AppFolders[i], Folder))
            continue;

        Length = lstrlenW(Folder);
        while (Length && Folder[Length - 1] == L'\\')
            Length--;
        if (!Length || Length >= ImageLength || ImagePath[Length] != L'\\' || Length <= BestLength)
            continue;
        if (CompareStringOrdinal(ImagePath, (int)Length, Folder, (int)Length, TRUE) != CSTR_EQUAL)
            continue;

        Best = &AppFolders[i];
        BestLength = Length;
    }

    if (!Best)
    {
        *AppId = AppDuplicateString(ImagePath, ImageLength);
        return *AppId ? S_OK : E_OUTOFMEMORY;
    }

    assert(BestLength < ImageLength && ImagePath[BestLength] == L'\\');
    GuidLength = lstrlenW(Best->Guid);
    Result = CoTaskMemAlloc((GuidLength + ImageLength - BestLength + 1) * sizeof(WCHAR));
    if (!Result)
        return E_OUTOFMEMORY;
    memcpy(Result, Best->Guid, GuidLength * sizeof(WCHAR));
    memcpy(Result + GuidLength, ImagePath + BestLength, (ImageLength - BestLength + 1) * sizeof(WCHAR));
    *AppId = Result;
    return S_OK;
}

static HRESULT
AppGetImagePath(HANDLE Process, PWSTR *ImagePath)
{
    WCHAR Buffer[MAX_PATH];
    WCHAR LongPath[MAX_PATH];
    DWORD Length = ARRAYSIZE(Buffer);
    DWORD LongLength;

    if (!QueryFullProcessImageNameW(Process, 0, Buffer, &Length))
        return HRESULT_FROM_WIN32(GetLastError());

    assert(Length < ARRAYSIZE(Buffer));
    /* The System process has an empty image name */
    if (!Length)
        return E_FAIL;

    LongLength = GetLongPathNameW(Buffer, LongPath, ARRAYSIZE(LongPath));
    if (LongLength && LongLength < ARRAYSIZE(LongPath))
        *ImagePath = AppDuplicateString(LongPath, LongLength);
    else
        *ImagePath = AppDuplicateString(Buffer, Length);
    return *ImagePath ? S_OK : E_OUTOFMEMORY;
}

static BOOL
AppHasExited(HANDLE Process)
{
    FILETIME CreationTime, ExitTime = { 0 }, KernelTime, UserTime;

    assert(Process);
    if (!GetProcessTimes(Process, &CreationTime, &ExitTime, &KernelTime, &UserTime))
        return FALSE;

    return ExitTime.dwLowDateTime != 0 || ExitTime.dwHighDateTime != 0;
}

static HRESULT
AppGetPackagedAppId(HANDLE Process, PWSTR *AppId)
{
    UINT32 Length = 0;
    UINT32 Size;
    PWSTR Buffer;
    LONG Error;

    Error = GetApplicationUserModelId(Process, &Length, NULL);
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return HRESULT_FROM_WIN32(Error == ERROR_SUCCESS ? ERROR_INVALID_DATA : Error);
    if (!Length)
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    Buffer = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!Buffer)
        return E_OUTOFMEMORY;

    Size = Length;
    Error = GetApplicationUserModelId(Process, &Size, Buffer);
    if (Error != ERROR_SUCCESS || !Size || Size > Length || Buffer[Size - 1] != UNICODE_NULL || !Buffer[0])
    {
        CoTaskMemFree(Buffer);
        return HRESULT_FROM_WIN32(Error != ERROR_SUCCESS ? Error : ERROR_INVALID_DATA);
    }

    *AppId = Buffer;
    return S_OK;
}

static HRESULT WINAPI
AppResolver_QueryInterface(IApplicationResolver *iface, REFIID riid, void **ppv)
{
    PAPP_RESOLVER This = impl_from_IApplicationResolver(iface);

    TRACE("%p %s %p\n", This, debugstr_guid(riid), ppv);

    if (!ppv)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IApplicationResolver))
    {
        *ppv = &This->IApplicationResolver_iface;
        IApplicationResolver_AddRef(iface);
        return S_OK;
    }

    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
AppResolver_AddRef(IApplicationResolver *iface)
{
    PAPP_RESOLVER This = impl_from_IApplicationResolver(iface);
    ULONG Ref = InterlockedIncrement(&This->Ref);

    assert(Ref > 1);
    return Ref;
}

static ULONG WINAPI
AppResolver_Release(IApplicationResolver *iface)
{
    PAPP_RESOLVER This = impl_from_IApplicationResolver(iface);
    ULONG Ref = InterlockedDecrement(&This->Ref);

    assert(Ref != (ULONG)-1);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

static HRESULT WINAPI
AppResolver_GetAppIDForShortcut(IApplicationResolver *iface, IShellItem *psi, PWSTR *ppszAppID)
{
    FIXME("%p %p %p: stub\n", iface, psi, ppszAppID);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetAppIDForShortcutObject(IApplicationResolver *iface, IShellLinkW *psl, IShellItem *psi,
                                      PWSTR *ppszAppID)
{
    FIXME("%p %p %p %p: stub\n", iface, psl, psi, ppszAppID);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetAppIDForWindow(IApplicationResolver *iface, HWND hwnd, PWSTR *ppszAppID, BOOL *pfPinningPrevented,
                              BOOL *pfExplicitAppID, BOOL *pfEmbeddedShortcutValid)
{
    FIXME("%p %p %p %p %p %p: stub\n", iface, hwnd, ppszAppID, pfPinningPrevented, pfExplicitAppID,
          pfEmbeddedShortcutValid);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetAppIDForProcess(IApplicationResolver *iface, DWORD dwProcessID, PWSTR *ppszAppID,
                               BOOL *pfPinningPrevented, BOOL *pfExplicitAppID, BOOL *pfEmbeddedShortcutValid)
{
    PWSTR ExplicitId = NULL;
    PWSTR ImagePath = NULL;
    PWSTR AppId = NULL;
    BOOL Explicit = FALSE;
    HANDLE Process;
    DWORD ExitCode;
    HRESULT hr;

    TRACE("%p %lu %p %p %p %p\n", iface, dwProcessID, ppszAppID, pfPinningPrevented, pfExplicitAppID,
          pfEmbeddedShortcutValid);

    if (!ppszAppID)
        return E_POINTER;
    *ppszAppID = NULL;
    if (pfPinningPrevented)
        *pfPinningPrevented = FALSE;
    if (pfExplicitAppID)
        *pfExplicitAppID = FALSE;
    if (pfEmbeddedShortcutValid)
        *pfEmbeddedShortcutValid = FALSE;

    if (!dwProcessID)
        return E_INVALIDARG;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, dwProcessID);
    if (!Process)
        return HRESULT_FROM_WIN32(GetLastError());

    if (!GetExitCodeProcess(Process, &ExitCode))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto Done;
    }
    /* STILL_ACTIVE is also a valid exit code */
    if (ExitCode != STILL_ACTIVE || AppHasExited(Process))
    {
        hr = E_ACCESSDENIED;
        goto Done;
    }

    hr = AppGetPackagedAppId(Process, &AppId);
    if (SUCCEEDED(hr))
    {
        Explicit = TRUE;
        goto Done;
    }

    if (dwProcessID == GetCurrentProcessId() &&
        SUCCEEDED(GetCurrentProcessExplicitAppUserModelID(&ExplicitId)) &&
        ExplicitId && ExplicitId[0])
    {
        AppId = ExplicitId;
        ExplicitId = NULL;
        Explicit = TRUE;
        hr = S_OK;
        goto Done;
    }
    /* FIXME: the explicit app user model ID that another process set is not returned */
    /* TODO: resolve the app ID through the Start menu shortcuts that launch the image */

    hr = AppGetImagePath(Process, &ImagePath);
    if (SUCCEEDED(hr))
        hr = AppIdFromImagePath(ImagePath, &AppId);

Done:
    CloseHandle(Process);
    CoTaskMemFree(ExplicitId);
    CoTaskMemFree(ImagePath);

    if (FAILED(hr))
    {
        assert(!AppId);
        return hr;
    }

    assert(AppId && AppId[0]);
    *ppszAppID = AppId;
    if (pfExplicitAppID)
        *pfExplicitAppID = Explicit;
    return S_OK;
}

static HRESULT WINAPI
AppResolver_GetShortcutForProcess(IApplicationResolver *iface, DWORD dwProcessID, IShellItem **ppsi)
{
    FIXME("%p %lu %p: stub\n", iface, dwProcessID, ppsi);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetBestShortcutForAppID(IApplicationResolver *iface, PCWSTR pszAppID, IShellItem **ppsi)
{
    FIXME("%p %s %p: stub\n", iface, debugstr_w(pszAppID), ppsi);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetBestShortcutAndAppIDForAppPath(IApplicationResolver *iface, PCWSTR pszAppPath, IShellItem **ppsi,
                                              PWSTR *ppszAppID)
{
    FIXME("%p %s %p %p: stub\n", iface, debugstr_w(pszAppPath), ppsi, ppszAppID);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_CanPinApp(IApplicationResolver *iface, IShellItem *psi)
{
    FIXME("%p %p: stub\n", iface, psi);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_CanPinAppShortcut(IApplicationResolver *iface, IShellLinkW *psl, IShellItem *psi)
{
    FIXME("%p %p %p: stub\n", iface, psl, psi);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GetRelaunchProperties(IApplicationResolver *iface, HWND hwnd, PWSTR *ppszAppID, PWSTR *ppszCmdLine,
                                  PWSTR *ppszIconResource, PWSTR *ppszDisplayNameResource, BOOL *pfPinnable)
{
    FIXME("%p %p %p %p %p %p %p: stub\n", iface, hwnd, ppszAppID, ppszCmdLine, ppszIconResource,
          ppszDisplayNameResource, pfPinnable);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GenerateShortcutFromWindowProperties(IApplicationResolver *iface, HWND hwnd, IShellItem **ppsi)
{
    FIXME("%p %p %p: stub\n", iface, hwnd, ppsi);
    return E_NOTIMPL;
}

static HRESULT WINAPI
AppResolver_GenerateShortcutFromItemProperties(IApplicationResolver *iface, IShellItem2 *psi2, IShellItem **ppsi)
{
    FIXME("%p %p %p: stub\n", iface, psi2, ppsi);
    return E_NOTIMPL;
}

static const IApplicationResolverVtbl AppResolverVtbl =
{
    AppResolver_QueryInterface,
    AppResolver_AddRef,
    AppResolver_Release,
    AppResolver_GetAppIDForShortcut,
    AppResolver_GetAppIDForShortcutObject,
    AppResolver_GetAppIDForWindow,
    AppResolver_GetAppIDForProcess,
    AppResolver_GetShortcutForProcess,
    AppResolver_GetBestShortcutForAppID,
    AppResolver_GetBestShortcutAndAppIDForAppPath,
    AppResolver_CanPinApp,
    AppResolver_CanPinAppShortcut,
    AppResolver_GetRelaunchProperties,
    AppResolver_GenerateShortcutFromWindowProperties,
    AppResolver_GenerateShortcutFromItemProperties,
};

static HRESULT WINAPI
ClassFactory_QueryInterface(IClassFactory *iface, REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = iface;
        IClassFactory_AddRef(iface);
        return S_OK;
    }

    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
ClassFactory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI
ClassFactory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI
ClassFactory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **ppv)
{
    PAPP_RESOLVER Resolver;
    HRESULT hr;

    TRACE("%p %s %p\n", outer, debugstr_guid(riid), ppv);

    if (!ppv)
        return E_POINTER;
    *ppv = NULL;

    if (outer)
        return CLASS_E_NOAGGREGATION;

    Resolver = HeapAlloc(GetProcessHeap(), 0, sizeof(*Resolver));
    if (!Resolver)
        return E_OUTOFMEMORY;

    Resolver->IApplicationResolver_iface.lpVtbl = &AppResolverVtbl;
    Resolver->Ref = 1;

    hr = IApplicationResolver_QueryInterface(&Resolver->IApplicationResolver_iface, riid, ppv);
    IApplicationResolver_Release(&Resolver->IApplicationResolver_iface);
    return hr;
}

static HRESULT WINAPI
ClassFactory_LockServer(IClassFactory *iface, BOOL fLock)
{
    TRACE("%d\n", fLock);
    return S_OK;
}

static IClassFactoryVtbl ClassFactoryVtbl =
{
    ClassFactory_QueryInterface,
    ClassFactory_AddRef,
    ClassFactory_Release,
    ClassFactory_CreateInstance,
    ClassFactory_LockServer,
};

static IClassFactory AppResolverFactory = { &ClassFactoryVtbl };

HRESULT WINAPI
DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv)
{
    TRACE("%s %s %p\n", debugstr_guid(rclsid), debugstr_guid(riid), ppv);

    if (!ppv)
        return E_POINTER;
    *ppv = NULL;

    if (IsEqualCLSID(rclsid, &CLSID_ApplicationResolver))
        return IClassFactory_QueryInterface(&AppResolverFactory, riid, ppv);

    return CLASS_E_CLASSNOTAVAILABLE;
}
