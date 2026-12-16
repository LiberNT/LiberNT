/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for ColorProfileGetDisplayDefault and ColorProfileGetDisplayUserScope
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>

static HRESULT (WINAPI *pColorProfileGetDisplayDefault)(int, LUID, UINT32, int, int, LPWSTR *);
static HRESULT (WINAPI *pColorProfileGetDisplayUserScope)(LUID, UINT32, int *);

START_TEST(DisplayProfile)
{
    const LPWSTR Untouched = (LPWSTR)0x77;
    HMODULE Module = LoadLibraryW(L"mscms.dll");
    DISPLAYCONFIG_PATH_INFO Paths[8];
    DISPLAYCONFIG_MODE_INFO Modes[16];
    UINT32 PathCount = _countof(Paths), ModeCount = _countof(Modes);
    LUID NoAdapter = { 0x12345678, 0x1234 }, Adapter;
    UINT32 Source;
    int Scope, Type, Subtype;
    LPWSTR Name;
    HRESULT Result;

    pColorProfileGetDisplayDefault = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(234));
    pColorProfileGetDisplayUserScope = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(235));
    ok(pColorProfileGetDisplayDefault && pColorProfileGetDisplayUserScope, "an export by number is missing\n");
    if (!pColorProfileGetDisplayDefault || !pColorProfileGetDisplayUserScope)
        return;

    Name = Untouched;
    ok_hex(pColorProfileGetDisplayDefault(0, NoAdapter, 0, 0, 0, &Name), E_INVALIDARG);
    ok(Name == Untouched, "a refused call wrote %p\n", Name);
    Scope = 77;
    ok_hex(pColorProfileGetDisplayUserScope(NoAdapter, 0, &Scope), E_INVALIDARG);
    ok_int(Scope, 77);

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL) != ERROR_SUCCESS || !PathCount)
    {
        skip("No active display\n");
        return;
    }
    Adapter = Paths[0].sourceInfo.adapterId;
    Source = Paths[0].sourceInfo.id;

    Scope = 77;
    ok_hex(pColorProfileGetDisplayUserScope(Adapter, Source, &Scope), S_OK);
    ok(Scope == 0 || Scope == 1, "scope %d\n", Scope);
    Scope = 77;
    ok_hex(pColorProfileGetDisplayUserScope(Adapter, 77, &Scope), E_INVALIDARG);
    ok_int(Scope, 77);

    for (Scope = -1; Scope <= 2; Scope++)
    {
        for (Type = -1; Type <= 2; Type++)
        {
            for (Subtype = -1; Subtype <= 9; Subtype++)
            {
                Name = Untouched;
                Result = pColorProfileGetDisplayDefault(Scope, Adapter, Source, Type, Subtype, &Name);
                if (Type >= 0 && Result == S_OK)
                {
                    ok(Name && Name != Untouched && *Name, "scope %d type %d subtype %d: no name\n", Scope, Type, Subtype);
                    LocalFree(Name);
                    continue;
                }
                ok(Result == (Type < 0 ? E_INVALIDARG : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)),
                   "scope %d type %d subtype %d: 0x%08lx\n", Scope, Type, Subtype, Result);
                ok(Name == Untouched, "scope %d type %d subtype %d: wrote %p\n", Scope, Type, Subtype, Name);
            }
        }
    }
}
