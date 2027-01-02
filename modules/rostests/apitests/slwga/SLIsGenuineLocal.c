/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for SLIsGenuineLocal
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <slpublic.h>
#include <slerror.h>

#define UNTOUCHED_STATE ((SL_GENUINE_STATE)0x5a5a5a5a)
#define UNTOUCHED_RESULT ((HRESULT)0x77777777)

typedef HRESULT (WINAPI *IS_GENUINE_LOCAL)(const SLID *, SL_GENUINE_STATE *, SL_NONGENUINE_UI_OPTIONS *);

static const SLID WindowsId = { 0x55c92734, 0xd682, 0x4d71, { 0x98, 0x3e, 0xd6, 0xec, 0x3f, 0x16, 0x05, 0x9f } };
static const SLID UnknownId = { 0x12345678, 0x1234, 0x1234, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static const SLID NullId;

static void TestFailures(IS_GENUINE_LOCAL IsGenuineLocal)
{
    static const struct
    {
        const char *Name;
        const SLID *AppId;
        BOOL PassState;
        BOOL PassOptions;
        int SizeDelta;
        const SLID *ComponentId;
        HRESULT Expected;
    } Tests[] =
    {
        { "no application",                NULL,       TRUE,  FALSE, 0,  NULL,       E_INVALIDARG },
        { "no state",                      &WindowsId, FALSE, FALSE, 0,  NULL,       E_INVALIDARG },
        { "no application and no state",   NULL,       FALSE, FALSE, 0,  NULL,       E_INVALIDARG },
        { "unknown and no state",          &UnknownId, FALSE, FALSE, 0,  NULL,       E_INVALIDARG },
        { "no application with options",   NULL,       TRUE,  TRUE,  0,  &WindowsId, E_INVALIDARG },
        { "small options",                 &WindowsId, TRUE,  TRUE,  -4, &WindowsId, E_INVALIDARG },
        { "large options",                 &WindowsId, TRUE,  TRUE,  4,  &WindowsId, E_INVALIDARG },
        { "zero size options",             &WindowsId, TRUE,  TRUE,  -(int)sizeof(SL_NONGENUINE_UI_OPTIONS), &WindowsId, E_INVALIDARG },
        { "no component",                  &WindowsId, TRUE,  TRUE,  0,  NULL,       E_INVALIDARG },
        { "unknown with zero size options", &UnknownId, TRUE, TRUE,  -(int)sizeof(SL_NONGENUINE_UI_OPTIONS), &WindowsId, E_INVALIDARG },
        { "unknown",                       &UnknownId, TRUE,  FALSE, 0,  NULL,       SL_E_PRODUCT_SKU_NOT_INSTALLED },
        { "unknown with options",          &UnknownId, TRUE,  TRUE,  0,  &WindowsId, SL_E_PRODUCT_SKU_NOT_INSTALLED },
        { "null identifier",               &NullId,    TRUE,  FALSE, 0,  NULL,       SL_E_PRODUCT_SKU_NOT_INSTALLED },
    };
    unsigned int i;

    for (i = 0; i < _countof(Tests); i++)
    {
        SL_NONGENUINE_UI_OPTIONS Options = { sizeof(Options) + Tests[i].SizeDelta, Tests[i].ComponentId, UNTOUCHED_RESULT };
        SL_GENUINE_STATE State = UNTOUCHED_STATE;
        HRESULT Result;

        Result = IsGenuineLocal(Tests[i].AppId, Tests[i].PassState ? &State : NULL, Tests[i].PassOptions ? &Options : NULL);
        ok(Result == Tests[i].Expected, "%s: returned 0x%08lx, expected 0x%08lx\n", Tests[i].Name, Result, Tests[i].Expected);
        ok(State == UNTOUCHED_STATE, "%s: state is 0x%x\n", Tests[i].Name, State);
        ok(Options.hResultUI == UNTOUCHED_RESULT, "%s: UI result is 0x%08lx\n", Tests[i].Name, Options.hResultUI);
    }
}

static void TestSystem(IS_GENUINE_LOCAL IsGenuineLocal)
{
    SL_NONGENUINE_UI_OPTIONS Options = { sizeof(Options), &WindowsId, UNTOUCHED_RESULT };
    SL_GENUINE_STATE State = UNTOUCHED_STATE, StateWithOptions = UNTOUCHED_STATE;
    HRESULT Result;

    Result = IsGenuineLocal(&WindowsId, &State, NULL);
    ok(Result == S_OK, "returned 0x%08lx\n", Result);
    if (is_reactos())
        ok(State == SL_GEN_STATE_OFFLINE, "state is 0x%x\n", State);
    else
        ok((unsigned int)State <= SL_GEN_STATE_LAST, "state is 0x%x\n", State);
    trace("System state: %u\n", State);

    if (State != SL_GEN_STATE_IS_GENUINE && State != SL_GEN_STATE_OFFLINE)
    {
        skip("State %u can display a dialog\n", State);
        return;
    }
    Result = IsGenuineLocal(&WindowsId, &StateWithOptions, &Options);
    ok(Result == S_OK, "returned 0x%08lx with options\n", Result);
    ok(StateWithOptions == State, "state is 0x%x with options, expected 0x%x\n", StateWithOptions, State);
    ok(Options.hResultUI == UNTOUCHED_RESULT, "UI result is 0x%08lx\n", Options.hResultUI);
}

START_TEST(SLIsGenuineLocal)
{
    IS_GENUINE_LOCAL IsGenuineLocal;
    HMODULE Module = LoadLibraryW(L"slwga.dll");

    ok(Module != NULL, "slwga.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;

    IsGenuineLocal = (IS_GENUINE_LOCAL)GetProcAddress(Module, "SLIsGenuineLocal");
    ok(IsGenuineLocal != NULL, "SLIsGenuineLocal is missing\n");
    if (IsGenuineLocal)
    {
        ok((IS_GENUINE_LOCAL)GetProcAddress(Module, MAKEINTRESOURCEA(228)) == IsGenuineLocal, "Ordinal 228 is not SLIsGenuineLocal\n");
        TestFailures(IsGenuineLocal);
        TestSystem(IsGenuineLocal);
    }
    FreeLibrary(Module);
}
