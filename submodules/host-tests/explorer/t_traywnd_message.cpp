/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tray window reports a translated start-menu result through the ATL lResult output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"

class CTestMenuBand : public IMenuBand
{
public:
    LRESULT Result = 0;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID InterfaceId, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = NULL;
        if (InterfaceId == IID_IUnknown || InterfaceId == IID_IMenuBand)
        {
            *Object = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE IsMenuMessage(MSG *) override { return S_FALSE; }

    HRESULT STDMETHODCALLTYPE TranslateMenuMessage(MSG *, LRESULT *ResultOut) override
    {
        *ResultOut = Result;
        return S_OK;
    }
};

static void TestTranslatedResult(LRESULT Translated)
{
    CTestMenuBand Band;
    CComObject<CTrayWindow> TrayObject;
    CTrayWindow *Tray = &TrayObject;
    LRESULT Result = (LRESULT)0x5555555555555555ll;
    BOOL Handled;

    Band.Result = Translated;
    Tray->m_StartMenuBand = &Band;
    Tray->m_hWnd = (HWND)1;

    Handled = Tray->ProcessWindowMessage((HWND)1, WM_COMMAND, 1, 2, Result, 0);
    CHECK(Handled == TRUE);
    CHECK(Result == Translated);
}

int main()
{
    TestTranslatedResult(0);
    TestTranslatedResult(0x1234);
    TestTranslatedResult((LRESULT)0x100000000ll);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
