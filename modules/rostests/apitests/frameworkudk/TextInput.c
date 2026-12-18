/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the text input settings of the Windows App SDK
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <winuser.h>
#include <objbase.h>

#define TEXT_ANALYSIS_CREATE_SOURCE 36
#define TEXT_INPUT_SET_TEXT_PREDICTION 45
#define TEXT_INPUT_SET_KEYBOARD_SKIN 46

static const GUID IID_TextAnalysisSource = { 0x688e1a58, 0x5094, 0x47c8, { 0xad, 0xc8, 0xfb, 0xce, 0xa6, 0x0a, 0xe9, 0x2b } };

static HRESULT (WINAPI *pSetTextPrediction)(HWND, INT);
static HRESULT (WINAPI *pSetKeyboardSkin)(INT, HWND);

typedef struct TEXT_SOURCE TEXT_SOURCE;

/* The methods of IDWriteTextAnalysisSource and the two that the framework adds */
typedef struct
{
    HRESULT (WINAPI *QueryInterface)(TEXT_SOURCE *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(TEXT_SOURCE *This);
    ULONG (WINAPI *Release)(TEXT_SOURCE *This);
    HRESULT (WINAPI *GetTextAtPosition)(TEXT_SOURCE *This, UINT32 Position, const WCHAR **Text, UINT32 *Length);
    HRESULT (WINAPI *GetTextBeforePosition)(TEXT_SOURCE *This, UINT32 Position, const WCHAR **Text, UINT32 *Length);
    INT (WINAPI *GetParagraphReadingDirection)(TEXT_SOURCE *This);
    HRESULT (WINAPI *GetLocaleName)(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, const WCHAR **Name);
    HRESULT (WINAPI *GetNumberSubstitution)(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, IUnknown **Substitution);
    BOOL (WINAPI *SupportsGetLocaleNameList)(TEXT_SOURCE *This);
    HRESULT (WINAPI *GetLocaleNameList)(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, const WCHAR **Names);
} TEXT_SOURCE_VTBL;

struct TEXT_SOURCE
{
    const TEXT_SOURCE_VTBL *lpVtbl;
    LONG References;
};

static const WCHAR SourceText[] = L"password \x25cf\x25cf";

static HRESULT WINAPI Source_QueryInterface(TEXT_SOURCE *This, REFIID Iid, void **Object)
{
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_TextAnalysisSource))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    This->References++;
    *Object = This;
    return S_OK;
}

static ULONG WINAPI Source_AddRef(TEXT_SOURCE *This)
{
    return ++This->References;
}

static ULONG WINAPI Source_Release(TEXT_SOURCE *This)
{
    return --This->References;
}

static HRESULT WINAPI Source_GetTextAtPosition(TEXT_SOURCE *This, UINT32 Position, const WCHAR **Text, UINT32 *Length)
{
    *Text = Position < ARRAYSIZE(SourceText) - 1 ? SourceText + Position : NULL;
    *Length = *Text ? ARRAYSIZE(SourceText) - 1 - Position : 0;
    return S_OK;
}

static HRESULT WINAPI Source_GetTextBeforePosition(TEXT_SOURCE *This, UINT32 Position, const WCHAR **Text, UINT32 *Length)
{
    *Text = Position && Position < ARRAYSIZE(SourceText) ? SourceText : NULL;
    *Length = *Text ? Position : 0;
    return S_OK;
}

static INT WINAPI Source_GetParagraphReadingDirection(TEXT_SOURCE *This)
{
    return 1;
}

static HRESULT WINAPI Source_GetLocaleName(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, const WCHAR **Name)
{
    *Length = 3;
    *Name = L"fr-FR";
    return S_OK;
}

static HRESULT WINAPI Source_GetNumberSubstitution(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, IUnknown **Substitution)
{
    *Length = 4;
    *Substitution = NULL;
    return S_OK;
}

static BOOL WINAPI Source_SupportsGetLocaleNameList(TEXT_SOURCE *This)
{
    return TRUE;
}

static HRESULT WINAPI Source_GetLocaleNameList(TEXT_SOURCE *This, UINT32 Position, UINT32 *Length, const WCHAR **Names)
{
    *Length = 3;
    *Names = L"fr-FR;en-US";
    return S_OK;
}

static const TEXT_SOURCE_VTBL SourceVtbl =
{
    Source_QueryInterface, Source_AddRef, Source_Release, Source_GetTextAtPosition, Source_GetTextBeforePosition,
    Source_GetParagraphReadingDirection, Source_GetLocaleName, Source_GetNumberSubstitution, Source_SupportsGetLocaleNameList,
    Source_GetLocaleNameList
};

static void Test_TextSource(HRESULT (WINAPI *pCreateSource)(TEXT_SOURCE *, TEXT_SOURCE **))
{
    TEXT_SOURCE Source = { &SourceVtbl, 1 }, *Proxy = NULL;
    IUnknown *Substitution, *Other;
    const WCHAR *Text;
    UINT32 Length, i;
    HRESULT hr;

    hr = pCreateSource(&Source, &Proxy);
    ok(hr == S_OK && Proxy, "got 0x%08lx\n", hr);
    if (FAILED(hr) || !Proxy)
        return;
    for (i = 0; i <= ARRAYSIZE(SourceText); i++)
    {
        hr = Proxy->lpVtbl->GetTextAtPosition(Proxy, i, &Text, &Length);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        ok(Text == (i < ARRAYSIZE(SourceText) - 1 ? SourceText + i : NULL), "%u: got %p\n", i, Text);
        ok(Length == (i < ARRAYSIZE(SourceText) - 1 ? ARRAYSIZE(SourceText) - 1 - i : 0), "%u: got %u\n", i, Length);
        hr = Proxy->lpVtbl->GetTextBeforePosition(Proxy, i, &Text, &Length);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        ok(Text == (i && i < ARRAYSIZE(SourceText) ? SourceText : NULL), "%u: got %p\n", i, Text);
    }
    ok(Proxy->lpVtbl->GetParagraphReadingDirection(Proxy) == 1, "the direction is lost\n");
    hr = Proxy->lpVtbl->GetLocaleName(Proxy, 2, &Length, &Text);
    ok(hr == S_OK && Length == 3 && Text && !lstrcmpW(Text, L"fr-FR"), "got 0x%08lx, %u, %s\n", hr, Length, wine_dbgstr_w(Text));
    hr = Proxy->lpVtbl->GetNumberSubstitution(Proxy, 2, &Length, &Substitution);
    ok(hr == S_OK && Length == 4 && !Substitution, "got 0x%08lx, %u, %p\n", hr, Length, Substitution);
    hr = Proxy->lpVtbl->QueryInterface(Proxy, &IID_TextAnalysisSource, (void **)&Other);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Other);
    Proxy->lpVtbl->Release(Proxy);
    ok(Source.References == 1, "%ld references are left\n", Source.References);
}

START_TEST(TextInput)
{
    static const INT Values[] = { TRUE, FALSE, -1, 2, TRUE };
    HMODULE Module = LoadLibraryW(L"Microsoft.Internal.FrameworkUdk.System.dll");
    const void *const *(WINAPI *pGetFunctionTableById)(ULONG, ULONG *, ULONG *);
    const void *const *Table;
    ULONG Size, Version;
    HWND Window, Child;
    HRESULT hr;
    UINT i;

    ok(Module != NULL, "the framework functions are missing, error %lu\n", GetLastError());
    if (!Module)
        return;
    pGetFunctionTableById = (void *)GetProcAddress(Module, "GetFunctionTableById");
    Table = pGetFunctionTableById(0, &Size, &Version);
    ok(Table != NULL && Size > TEXT_INPUT_SET_TEXT_PREDICTION * sizeof(void *), "table %p of %lu bytes\n", Table, Size);
    pSetTextPrediction = (void *)Table[TEXT_INPUT_SET_TEXT_PREDICTION];
    pSetKeyboardSkin = (void *)Table[TEXT_INPUT_SET_KEYBOARD_SKIN];
    Test_TextSource((void *)Table[TEXT_ANALYSIS_CREATE_SOURCE]);

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Window = CreateWindowExW(0, L"STATIC", NULL, WS_OVERLAPPEDWINDOW, 0, 0, 99, 99, NULL, NULL, NULL, NULL);
    Child = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 9, 9, Window, NULL, NULL, NULL);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        hr = pSetTextPrediction(Window, Values[i]);
        ok(hr == S_OK, "%d: got 0x%08lx\n", Values[i], hr);
        hr = pSetTextPrediction(Child, Values[i]);
        ok(hr == S_OK, "%d for a child: got 0x%08lx\n", Values[i], hr);
        hr = pSetKeyboardSkin(Values[i], Window);
        ok(hr == ((UINT)Values[i] <= 1 ? S_OK : E_INVALIDARG), "skin %d: got 0x%08lx\n", Values[i], hr);
        hr = pSetKeyboardSkin(Values[i], NULL);
        ok(hr == ((UINT)Values[i] <= 1 ? S_OK : E_INVALIDARG), "skin %d without a window: got 0x%08lx\n",
           Values[i], hr);
    }
    hr = pSetTextPrediction(NULL, TRUE);
    ok(hr == S_OK, "got 0x%08lx without a window\n", hr);
    hr = pSetTextPrediction((HWND)(ULONG_PTR)0x1234, TRUE);
    ok(hr == S_OK, "got 0x%08lx for a bad window\n", hr);
    hr = pSetTextPrediction(GetDesktopWindow(), TRUE);
    ok(hr == S_OK, "got 0x%08lx for the desktop\n", hr);
    DestroyWindow(Window);
    hr = pSetTextPrediction(Window, TRUE);
    ok(hr == S_OK, "got 0x%08lx for a destroyed window\n", hr);
    CoUninitialize();
}
