/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SHFindComputer returns a BOOL and releases the search menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostshell.h"
#include "dll/win32/shell32/utils.cpp"

static HRESULT Activation, Invocation;
static UINT Activations, Invocations, Releases;

static struct CSearchMenu : IContextMenu
{
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { Releases++; return 0; }
    STDMETHODIMP QueryContextMenu(HMENU, UINT, UINT, UINT, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetCommandString(UINT_PTR, UINT, UINT *, LPSTR, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override
    {
        HOST_CHECK(Info->cbSize == sizeof(*Info));
        HOST_CHECK(Info->lpParameters && !strcmp(Info->lpParameters, "{996E1EB1-B524-11D1-9120-00A0C98BA67D}"));
        HOST_CHECK(Info->nShow == SW_SHOWNORMAL);
        HOST_CHECK(Releases == 0);
        Invocations++;
        return Invocation;
    }
} Menu;

extern "C" HRESULT WINAPI CoCreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *Object)
{
    Activations++;
    *Object = SUCCEEDED(Activation) ? static_cast<IContextMenu *>(&Menu) : NULL;
    return Activation;
}

static void CheckFind(HRESULT CreateResult, HRESULT InvokeResult, BOOL Expected)
{
    BOOL Found;

    Activation = CreateResult;
    Invocation = InvokeResult;
    Activations = Invocations = Releases = 0;
    Found = SHFindComputer(NULL, NULL);
    HOST_CHECK_MSG(Found == Expected, "activation %#x, invocation %#x, got %d, expected %d", CreateResult, InvokeResult, Found, Expected);
    HOST_CHECK(Activations == 1);
    HOST_CHECK(Invocations == (SUCCEEDED(CreateResult) ? 1u : 0u));
    HOST_CHECK(Releases == Invocations);
}

int main()
{
    CheckFind(REGDB_E_CLASSNOTREG, S_OK, FALSE);
    CheckFind(E_OUTOFMEMORY, S_OK, FALSE);
    CheckFind(S_OK, E_FAIL, FALSE);
    CheckFind(S_OK, S_OK, TRUE);
    return HOST_CHECK_DONE();
}
