/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     System services of the Windows App SDK
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <appmodel.h>
#include <eventtoken.h>

#define NDEBUG
#include <debug.h>

#include <libernt/dcompsurface.h>
#include "private.h"
#include "tables.h"

typedef struct ICoreApplicationPrivate ICoreApplicationPrivate;

typedef struct ICoreApplicationPrivateVtbl
{
    HRESULT (WINAPI *QueryInterface)(ICoreApplicationPrivate *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(ICoreApplicationPrivate *This);
    ULONG (WINAPI *Release)(ICoreApplicationPrivate *This);
    void *Inspectable[3];
    void *View[5];
    HRESULT (WINAPI *AddFinalUnhandledErrorDetected)(ICoreApplicationPrivate *This, IUnknown *Handler, EventRegistrationToken *Token);
    HRESULT (WINAPI *RemoveFinalUnhandledErrorDetected)(ICoreApplicationPrivate *This, EventRegistrationToken Token);
} ICoreApplicationPrivateVtbl;

struct ICoreApplicationPrivate
{
    const ICoreApplicationPrivateVtbl *lpVtbl;
};

static const GUID IID_ICoreApplicationPrivate = {0x17b0e613, 0x942a, 0x422d, {0x90, 0x4c, 0xf9, 0x0d, 0xc7, 0x1a, 0x7d, 0xae}};

typedef struct IDCompositionDesktopDevicePartner IDCompositionDesktopDevicePartner;

typedef struct IDCompositionDesktopDevicePartnerVtbl
{
    HRESULT (WINAPI *QueryInterface)(IDCompositionDesktopDevicePartner *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(IDCompositionDesktopDevicePartner *This);
    ULONG (WINAPI *Release)(IDCompositionDesktopDevicePartner *This);
    void *DesktopDevice[26];
    HRESULT (WINAPI *OpenSharedResource)(IDCompositionDesktopDevicePartner *This, HANDLE Handle, REFIID Iid, void **Object);
    void *Partner[15];
    HRESULT (WINAPI *GetCurrentBatchID)(IDCompositionDesktopDevicePartner *This, ULONG *Id);
    HRESULT (WINAPI *GetLastConfirmedBatchId)(IDCompositionDesktopDevicePartner *This, ULONG *Id);
} IDCompositionDesktopDevicePartnerVtbl;

struct IDCompositionDesktopDevicePartner
{
    const IDCompositionDesktopDevicePartnerVtbl *lpVtbl;
};

C_ASSERT(FIELD_OFFSET(IDCompositionDesktopDevicePartnerVtbl, OpenSharedResource) == 29 * sizeof(void *));
C_ASSERT(FIELD_OFFSET(IDCompositionDesktopDevicePartnerVtbl, GetCurrentBatchID) == 45 * sizeof(void *));

static const GUID IID_IDCompositionDesktopDevicePartner6 = {0xd14b6158, 0xc3fa, 0x4bce, {0x9c, 0x1f, 0xb6, 0x1d, 0x86, 0x65, 0xea, 0xb0}};

typedef struct ITextFormatCallbacks ITextFormatCallbacks;

typedef struct ITextFormatCallbacksVtbl
{
    HRESULT (WINAPI *QueryInterface)(ITextFormatCallbacks *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(ITextFormatCallbacks *This);
    ULONG (WINAPI *Release)(ITextFormatCallbacks *This);
    HRESULT (WINAPI *GetTextAtPosition)(ITextFormatCallbacks *This, UINT32 Position, const WCHAR **Text, UINT32 *Length);
    HRESULT (WINAPI *GetTextBeforePosition)(ITextFormatCallbacks *This, UINT32 Position, const WCHAR **Text, UINT32 *Length);
    INT (WINAPI *GetParagraphReadingDirection)(ITextFormatCallbacks *This);
} ITextFormatCallbacksVtbl;

struct ITextFormatCallbacks
{
    const ITextFormatCallbacksVtbl *lpVtbl;
};

typedef struct ICompositionBatchQuery ICompositionBatchQuery;

typedef struct ICompositionBatchQueryVtbl
{
    HRESULT (WINAPI *QueryInterface)(ICompositionBatchQuery *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(ICompositionBatchQuery *This);
    ULONG (WINAPI *Release)(ICompositionBatchQuery *This);
    HRESULT (WINAPI *GetCurrentBatchID)(ICompositionBatchQuery *This, ULONG *Id);
    HRESULT (WINAPI *GetLastConfirmedBatchId)(ICompositionBatchQuery *This, ULONG *Id);
} ICompositionBatchQueryVtbl;

struct ICompositionBatchQuery
{
    const ICompositionBatchQueryVtbl *lpVtbl;
};

typedef struct _BATCH_QUERY
{
    ICompositionBatchQuery Interface;
    LONG References;
    IDCompositionDesktopDevicePartner *Device;
} BATCH_QUERY;

HRESULT WINAPI DCompositionCreateSharedVisualHandle(HANDLE *Handle);
BOOL WINAPI IsShellManagedWindow(HWND Window);

#define DECLARE_MISSING(Name) \
static HRESULT __cdecl Name(void) \
{ \
    DPRINT1(#Name " is not implemented\n"); \
    return E_NOTIMPL; \
}
#define DECLARE_NOTHING(Name)

/* TODO: the functions that a table marks as MISSING */
FUNCTION_TABLE_0(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_1(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_2(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_3(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_4(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_5(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_6(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_7(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_8(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_9(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_10(DECLARE_NOTHING, DECLARE_MISSING)
FUNCTION_TABLE_11(DECLARE_NOTHING, DECLARE_MISSING)

static HRESULT
GetCoreApplication(ICoreApplicationPrivate **Application)
{
    static const WCHAR Name[] = L"Windows.ApplicationModel.Core.CoreApplication";
    HSTRING_HEADER Header;
    HSTRING Class;
    HRESULT hr;

    hr = WindowsCreateStringReference(Name, ARRAYSIZE(Name) - 1, &Header, &Class);
    if (FAILED(hr))
        return hr;
    return RoGetActivationFactory(Class, &IID_ICoreApplicationPrivate, (void **)Application);
}

static HRESULT __cdecl
FinalUnhandledErrorDetected_RegisterHandler(IUnknown *Handler, EventRegistrationToken *Token)
{
    ICoreApplicationPrivate *Application;
    HRESULT hr;

    hr = GetCoreApplication(&Application);
    if (FAILED(hr))
        return hr;
    hr = Application->lpVtbl->AddFinalUnhandledErrorDetected(Application, Handler, Token);
    Application->lpVtbl->Release(Application);
    return hr;
}

static HRESULT __cdecl
FinalUnhandledErrorDetected_UnregisterHandler(EventRegistrationToken *Token)
{
    ICoreApplicationPrivate *Application;
    HRESULT hr;

    hr = GetCoreApplication(&Application);
    if (FAILED(hr))
        return hr;
    hr = Application->lpVtbl->RemoveFinalUnhandledErrorDetected(Application, *Token);
    Application->lpVtbl->Release(Application);
    return hr;
}

/* TODO: there is no diagnostics host that could connect to the port, so the callback never runs */
static HRESULT __cdecl
VisualDiagnosticsPort_Register(PCWSTR Name, HRESULT (__cdecl *Callback)(void *, const void *, int), void *Context)
{
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Callback);
    UNREFERENCED_PARAMETER(Context);
    return S_OK;
}

static HRESULT __cdecl
VisualDiagnosticsPort_Unregister(void)
{
    return S_OK;
}

static HRESULT __cdecl
ResourceManager_GetDefaultResourcePathForPackageFullName(PCWSTR Package, PWSTR *Path)
{
    static const WCHAR File[] = L"\\resources.pri";
    UINT32 Length = 0;
    PWSTR Buffer;
    LONG Error;

    *Path = NULL;
    Error = Package ? GetPackagePathByFullName(Package, &Length, NULL) : GetCurrentPackagePath(&Length, NULL);
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return HRESULT_FROM_WIN32(Error);

    Buffer = CoTaskMemAlloc((Length + ARRAYSIZE(File)) * sizeof(WCHAR));
    if (!Buffer)
        return E_OUTOFMEMORY;
    Error = Package ? GetPackagePathByFullName(Package, &Length, Buffer) : GetCurrentPackagePath(&Length, Buffer);
    if (Error)
    {
        CoTaskMemFree(Buffer);
        return HRESULT_FROM_WIN32(Error);
    }
    wcscat(Buffer, File);
    *Path = Buffer;
    return S_OK;
}

static HRESULT __cdecl
Mui_PropagateApplicationLanguages(void)
{
    return S_OK;
}

/* FIXME: only the language itself is returned, its fallback languages are left out */
static HRESULT __cdecl
Mui_GetFontFallbackLanguageList(PCWSTR Language, SIZE_T Size, PWSTR Buffer, SIZE_T *Needed)
{
    SIZE_T Length = wcslen(Language) + 1;

    *Needed = Length;
    if (Size < Length)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    memcpy(Buffer, Language, Length * sizeof(WCHAR));
    return S_OK;
}

/* The first strong character decides, as in rules P2 and P3 of the Unicode Bidirectional Algorithm */
static HRESULT __cdecl
TextAnalysis_GetContentReadingDirection(IUnknown *Analyzer, ITextFormatCallbacks *Callbacks, UINT32 Position, UINT32 Length,
                                        INT *Direction, BOOL *Ambiguous)
{
    UINT32 Available, Index;
    const WCHAR *Text;
    WORD Type;
    HRESULT hr;

    UNREFERENCED_PARAMETER(Analyzer);

    *Direction = Callbacks->lpVtbl->GetParagraphReadingDirection(Callbacks);
    *Ambiguous = TRUE;

    while (Length)
    {
        hr = Callbacks->lpVtbl->GetTextAtPosition(Callbacks, Position, &Text, &Available);
        if (FAILED(hr))
            return hr;
        if (!Text || !Available)
            break;

        Available = min(Available, Length);
        for (Index = 0; Index < Available; ++Index)
        {
            if (!GetStringTypeW(CT_CTYPE2, &Text[Index], 1, &Type) || (Type != C2_LEFTTORIGHT && Type != C2_RIGHTTOLEFT))
                continue;
            *Direction = Type == C2_RIGHTTOLEFT;
            *Ambiguous = FALSE;
            return S_OK;
        }
        Position += Available;
        Length -= Available;
    }
    return S_OK;
}

/* The callbacks derive from IDWriteTextAnalysisSource */
/* FIXME: font fallback does not see the list of locales, only the first one */
static HRESULT __cdecl
TextAnalysis_CreateDWritePrivateTextAnalysisSourceProxy(ITextFormatCallbacks *Callbacks, void **Source)
{
    static const GUID IID_TextAnalysisSource = {0x688e1a58, 0x5094, 0x47c8, {0xad, 0xc8, 0xfb, 0xce, 0xa6, 0x0a, 0xe9, 0x2b}};

    return Callbacks->lpVtbl->QueryInterface(Callbacks, &IID_TextAnalysisSource, Source);
}

/* FIXME: the text keeps the locale its format was created with */
static HRESULT __cdecl
TextAnalysis_SetLocaleNameList(IUnknown *Format, PCWSTR Locales)
{
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Locales);
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetWindowIdFromWindow(HWND Window, UINT64 *Id)
{
    *Id = (ULONG_PTR)Window;
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetWindowFromWindowId(UINT64 Id, HWND *Window)
{
    *Window = (HWND)(ULONG_PTR)Id;
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetDisplayIdFromMonitor(HMONITOR Monitor, UINT64 *Id)
{
    *Id = (ULONG_PTR)Monitor;
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetMonitorFromDisplayId(UINT64 Id, HMONITOR *Monitor)
{
    *Monitor = (HMONITOR)(ULONG_PTR)Id;
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetIconIdFromIcon(HICON Icon, UINT64 *Id)
{
    *Id = (ULONG_PTR)Icon;
    return S_OK;
}

static HRESULT __cdecl
Windowing_GetIconFromIconId(UINT64 Id, HICON *Icon)
{
    *Icon = (HICON)(ULONG_PTR)Id;
    return S_OK;
}

static HRESULT __cdecl
DCompPrivates_CreateSharedVisualHandle(HANDLE *Handle)
{
    return DCompositionCreateSharedVisualHandle(Handle);
}

static HRESULT __cdecl
DCompPrivates_ResizeDCompositionSurface(IUnknown *Surface, UINT Width, UINT Height)
{
    ILiberNTCompositionSurface *Private;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Surface, &IID_ILiberNTCompositionSurface, (void **)&Private);
    if (FAILED(hr))
        return hr;
    hr = Private->lpVtbl->Resize(Private, Width, Height);
    Private->lpVtbl->Release(Private);
    return hr;
}

static HRESULT __cdecl
DCompPrivates_OpenSharedDCompositionObject(IUnknown *Device, HANDLE Handle, REFIID Iid, void **Object)
{
    IDCompositionDesktopDevicePartner *Partner;
    HRESULT hr;

    *Object = NULL;
    hr = IUnknown_QueryInterface(Device, &IID_IDCompositionDesktopDevicePartner6, (void **)&Partner);
    if (FAILED(hr))
        return hr;
    hr = Partner->lpVtbl->OpenSharedResource(Partner, Handle, Iid, Object);
    Partner->lpVtbl->Release(Partner);
    return hr;
}

/* FIXME: visuals have no size of their own, they are as large as what they show */
static HRESULT __cdecl
DCompPrivates_SetVisualRelativeSize(IUnknown *Visual, FLOAT Width, FLOAT Height)
{
    UNREFERENCED_PARAMETER(Visual);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    return S_OK;
}

static HRESULT __cdecl
DCompPrivates_SetVisualSize(IUnknown *Visual, FLOAT Width, FLOAT Height)
{
    return DCompPrivates_SetVisualRelativeSize(Visual, Width, Height);
}

static HRESULT WINAPI
BatchQuery_QueryInterface(ICompositionBatchQuery *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    This->lpVtbl->AddRef(This);
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
BatchQuery_AddRef(ICompositionBatchQuery *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, BATCH_QUERY, Interface)->References);
}

static ULONG WINAPI
BatchQuery_Release(ICompositionBatchQuery *This)
{
    BATCH_QUERY *Query = CONTAINING_RECORD(This, BATCH_QUERY, Interface);
    ULONG References = InterlockedDecrement(&Query->References);

    if (References == 0)
    {
        Query->Device->lpVtbl->Release(Query->Device);
        free(Query);
    }
    return References;
}

static HRESULT WINAPI
BatchQuery_GetCurrentBatchID(ICompositionBatchQuery *This, ULONG *Id)
{
    BATCH_QUERY *Query = CONTAINING_RECORD(This, BATCH_QUERY, Interface);

    return Query->Device->lpVtbl->GetCurrentBatchID(Query->Device, Id);
}

static HRESULT WINAPI
BatchQuery_GetLastConfirmedBatchId(ICompositionBatchQuery *This, ULONG *Id)
{
    BATCH_QUERY *Query = CONTAINING_RECORD(This, BATCH_QUERY, Interface);

    return Query->Device->lpVtbl->GetLastConfirmedBatchId(Query->Device, Id);
}

static const ICompositionBatchQueryVtbl BatchQueryVtbl =
{
    BatchQuery_QueryInterface,
    BatchQuery_AddRef,
    BatchQuery_Release,
    BatchQuery_GetCurrentBatchID,
    BatchQuery_GetLastConfirmedBatchId
};

static HRESULT __cdecl
DCompPrivates_CreateCompositionBatchQuery(IUnknown *Device, ICompositionBatchQuery **Object)
{
    BATCH_QUERY *Query;
    HRESULT hr;

    *Object = NULL;
    Query = calloc(1, sizeof(*Query));
    if (!Query)
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(Device, &IID_IDCompositionDesktopDevicePartner6, (void **)&Query->Device);
    if (FAILED(hr))
    {
        free(Query);
        return hr;
    }
    Query->Interface.lpVtbl = &BatchQueryVtbl;
    Query->References = 1;
    *Object = &Query->Interface;
    return S_OK;
}

static HRESULT __cdecl
InputPrivates_IsShellManagedHwnd(HWND Window, BOOLEAN *Managed)
{
    *Managed = IsShellManagedWindow(Window) != FALSE;
    return S_OK;
}

static HRESULT __cdecl
AutomationExtension_IsUiaEndpointsSupported(BOOLEAN *Supported)
{
    *Supported = FALSE;
    return S_OK;
}

#define TABLE_ENTRY(Name) Name,

static const void * const FunctionTable0[] = { FUNCTION_TABLE_0(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable1[] = { FUNCTION_TABLE_1(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable2[] = { FUNCTION_TABLE_2(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable3[] = { FUNCTION_TABLE_3(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable4[] = { FUNCTION_TABLE_4(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable5[] = { FUNCTION_TABLE_5(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable6[] = { FUNCTION_TABLE_6(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable7[] = { FUNCTION_TABLE_7(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable8[] = { FUNCTION_TABLE_8(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable9[] = { FUNCTION_TABLE_9(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable10[] = { FUNCTION_TABLE_10(TABLE_ENTRY, TABLE_ENTRY) };
static const void * const FunctionTable11[] = { FUNCTION_TABLE_11(TABLE_ENTRY, TABLE_ENTRY) };

static const struct
{
    const void * const *Functions;
    ULONG Size;
    ULONG Version;
} FunctionTables[] =
{
    { FunctionTable0, sizeof(FunctionTable0), 5 },
    { FunctionTable1, sizeof(FunctionTable1), 0 },
    { FunctionTable2, sizeof(FunctionTable2), 0 },
    { FunctionTable3, sizeof(FunctionTable3), 0 },
    { FunctionTable4, sizeof(FunctionTable4), 0 },
    { FunctionTable5, sizeof(FunctionTable5), 1 },
    { FunctionTable6, sizeof(FunctionTable6), 0 },
    { FunctionTable7, sizeof(FunctionTable7), 1 },
    { FunctionTable8, sizeof(FunctionTable8), 0 },
    { FunctionTable9, sizeof(FunctionTable9), 0 },
    { FunctionTable10, sizeof(FunctionTable10), 2 },
    { FunctionTable11, sizeof(FunctionTable11), 3 },
};

const void * const *
WINAPI
GetFunctionTableById(
    _In_ ULONG Id,
    _Out_ ULONG *Size,
    _Out_ ULONG *Version)
{
    if (Id >= ARRAYSIZE(FunctionTables))
    {
        *Size = 0;
        *Version = 0;
        return NULL;
    }

    *Size = FunctionTables[Id].Size;
    *Version = FunctionTables[Id].Version;
    return FunctionTables[Id].Functions;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
