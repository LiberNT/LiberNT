/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the helpers for input objects answer with and without an object
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <apitest.h>

#include <initguid.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>

typedef HRESULT (WINAPI *TRANSLATE_KEY)(IUnknown *, MSG *);
typedef HRESULT (WINAPI *ACTIVATE)(IUnknown *, BOOL, MSG *);
typedef HRESULT (WINAPI *HAS_FOCUS)(IUnknown *);

#define ANSWER ((HRESULT)0x80041234)

/* An object with a method table for the one interface that it has */
static const IID *Offered;
static HRESULT Refusal;
static LONG References;
static UINT Asked;

static HRESULT WINAPI QueryInterface(IInputObject *Object, REFIID Interface, void **Result)
{
    *Result = NULL;
    if (!Offered || !IsEqualIID(Interface, Offered))
        return Refusal;
    *Result = Object;
    References++;
    return S_OK;
}

static ULONG WINAPI AddRef(IInputObject *Object)
{
    return ++References;
}

static ULONG WINAPI Release(IInputObject *Object)
{
    return --References;
}

static HRESULT WINAPI UIActivateIO(IInputObject *Object, BOOL Activate, MSG *Message)
{
    Asked++;
    ok(Activate == TRUE && !Message, "%u: activation %d, %p\n", Asked, Activate, Message);
    return ANSWER;
}

static HRESULT WINAPI HasFocusIO(IInputObject *Object)
{
    Asked++;
    return ANSWER;
}

static HRESULT WINAPI TranslateAcceleratorIO(IInputObject *Object, MSG *Message)
{
    Asked++;
    ok(Message && Message->message == WM_KEYDOWN, "%u: another key\n", Asked);
    return ANSWER;
}

static IInputObjectVtbl InputTable = { QueryInterface, AddRef, Release, UIActivateIO, HasFocusIO, TranslateAcceleratorIO };
static IInputObject Input = { &InputTable };

static void Offer(const IID *Interface, HRESULT Error)
{
    Offered = Interface;
    Refusal = Error;
    References = 1;
    Asked = 0;
}

static void TestInput(HMODULE Module)
{
    static const HRESULT Errors[] = { E_NOINTERFACE, E_ACCESSDENIED };
    TRANSLATE_KEY Translate = (TRANSLATE_KEY)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(478));
    ACTIVATE Activate = (ACTIVATE)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(479));
    HAS_FOCUS HasFocus = (HAS_FOCUS)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(481));
    IUnknown *Object = (IUnknown *)&Input;
    MSG Key = { NULL, WM_KEYDOWN, VK_TAB };
    UINT i;

    ok(Translate != NULL, "Missing IUnknown_TranslateAcceleratorIO (478)\n");
    ok(Activate != NULL, "Missing IUnknown_UIActivateIO (479)\n");
    ok(HasFocus != NULL, "Missing IUnknown_HasFocusIO (481)\n");
    if (!Translate || !Activate || !HasFocus)
        return;

    ok_hex(Translate(NULL, &Key), E_FAIL);
    ok_hex(Activate(NULL, TRUE, NULL), E_FAIL);
    ok_hex(HasFocus(NULL), E_FAIL);
    for (i = 0; i < _countof(Errors); i++)
    {
        Offer(NULL, Errors[i]);
        ok_hex(Translate(Object, &Key), Errors[i]);
        ok_hex(Activate(Object, TRUE, NULL), Errors[i]);
        ok_hex(HasFocus(Object), Errors[i]);
    }

    Offer(&IID_IInputObject, E_NOINTERFACE);
    ok_hex(Translate(Object, &Key), ANSWER);
    ok_hex(Activate(Object, TRUE, NULL), ANSWER);
    ok_hex(HasFocus(Object), ANSWER);
    ok(Asked == 3, "%u calls\n", Asked);
    ok(References == 1, "%ld references\n", References);
}

START_TEST(InputObject)
{
    HMODULE Module = LoadLibraryW(L"shlwapi.dll");

    ok(Module != NULL, "Cannot load shlwapi.dll, error %lu\n", GetLastError());
    if (!Module)
        return;
    TestInput(Module);
    FreeLibrary(Module);
}
