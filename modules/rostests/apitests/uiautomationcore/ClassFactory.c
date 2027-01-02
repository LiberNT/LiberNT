/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the class factories of UI Automation
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <initguid.h>
#include <ole2.h>
#include <uiautomation.h>

static const CLSID NoClass;

typedef HRESULT (WINAPI *PFN_GETCLASSOBJECT)(REFCLSID, REFIID, void **);

static
void
TestFactory(
    _In_ PFN_GETCLASSOBJECT GetClassObject,
    _In_ REFCLSID Asked,
    _In_ REFCLSID Later,
    _In_ HRESULT SecondVersion)
{
    IUIAutomation2 *Second = NULL;
    IUIAutomation *First = NULL;
    IClassFactory *Factory = NULL;
    CLSID Class = *Asked;
    HRESULT hr;

    hr = GetClassObject(&Class, &IID_IClassFactory, (void **)&Factory);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    Class = *Later;
    hr = IClassFactory_CreateInstance(Factory, NULL, &IID_IUIAutomation, (void **)&First);
    ok_hex(hr, S_OK);
    ok(First != NULL, "No object\n");
    if (First != NULL)
        IUIAutomation_Release(First);

    hr = IClassFactory_CreateInstance(Factory, NULL, &IID_IUIAutomation2, (void **)&Second);
    ok_hex(hr, SecondVersion);
    ok((Second != NULL) == SUCCEEDED(SecondVersion), "Got the object %p\n", Second);
    if (Second != NULL)
        IUIAutomation2_Release(Second);
    IClassFactory_Release(Factory);
}

static
void
TestCreate(
    _In_ REFCLSID Class)
{
    IUIAutomation *Automation = NULL;
    HRESULT hr;

    hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&Automation);
    ok_hex(hr, S_OK);
    ok(Automation != NULL, "No object\n");
    if (Automation != NULL)
        IUIAutomation_Release(Automation);
}

START_TEST(ClassFactory)
{
    PFN_GETCLASSOBJECT GetClassObject;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    GetClassObject = (PFN_GETCLASSOBJECT)(ULONG_PTR)GetProcAddress(LoadLibraryW(L"uiautomationcore.dll"),
                                                                   "DllGetClassObject");
    ok(GetClassObject != NULL, "No DllGetClassObject\n");
    if (GetClassObject != NULL)
    {
        TestFactory(GetClassObject, &CLSID_CUIAutomation, &NoClass, E_NOINTERFACE);
        TestFactory(GetClassObject, &CLSID_CUIAutomation, &CLSID_CUIAutomation8, E_NOINTERFACE);
        TestFactory(GetClassObject, &CLSID_CUIAutomation8, &NoClass, S_OK);
        TestFactory(GetClassObject, &CLSID_CUIAutomation8, &CLSID_CUIAutomation, S_OK);
    }
    TestCreate(&CLSID_CUIAutomation);
    TestCreate(&CLSID_CUIAutomation8);
    CoUninitialize();
}
