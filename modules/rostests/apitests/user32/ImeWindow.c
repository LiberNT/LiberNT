/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input method window and context regression tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <imm.h>

static LRESULT CALLBACK ImeParentProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void SetContexts(HWND *Windows, HIMC Context)
{
    for (UINT i = 0; i < 3; ++i)
        ok(ImmAssociateContextEx(Windows[i], Context, 0), "window %u: ImmAssociateContextEx failed\n", i);
}

static HIMC ContextOf(HWND Window)
{
    HIMC Context = ImmGetContext(Window);

    if (Context)
        ImmReleaseContext(Window, Context);
    return Context;
}

/* The flags are a mask: IACE_CHILDREN adds the descendants, IACE_DEFAULT replaces the context, IACE_IGNORENOCONTEXT
 * leaves out the windows that have none, and other bits do nothing */
static void Test_AssociateFlags(HINSTANCE Instance)
{
    static const DWORD Flags[] = { 0, IACE_CHILDREN, IACE_DEFAULT, IACE_IGNORENOCONTEXT, IACE_CHILDREN | IACE_DEFAULT,
        IACE_CHILDREN | IACE_IGNORENOCONTEXT, IACE_DEFAULT | IACE_IGNORENOCONTEXT,
        IACE_CHILDREN | IACE_DEFAULT | IACE_IGNORENOCONTEXT, 2, 0x40 };
    HWND Windows[3];
    HIMC Default, Custom, New, Old, Expected;

    Windows[0] = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 100, 100, NULL, NULL, Instance, NULL);
    Windows[1] = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 50, 50, Windows[0], NULL, Instance, NULL);
    Windows[2] = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 20, 20, Windows[1], NULL, Instance, NULL);
    Default = ContextOf(Windows[0]);
    Custom = ImmCreateContext();
    ok(Default != NULL && Custom != NULL, "contexts %p, %p\n", Default, Custom);
    for (UINT i = 0; i < ARRAYSIZE(Flags); ++i)
    {
        for (UINT k = 0; k < 3; ++k)
        {
            Old = k == 2 ? NULL : Default;
            New = k == 0 ? NULL : k == 1 ? Custom : Default;
            SetContexts(Windows, Old);
            ok(ImmAssociateContextEx(Windows[0], New, Flags[i]), "flags %#lx: ImmAssociateContextEx failed\n", Flags[i]);
            for (UINT w = 0; w < 3; ++w)
            {
                Expected = (Flags[i] & IACE_DEFAULT) ? Default : New;
                if ((w != 0 && !(Flags[i] & IACE_CHILDREN)) || (Old == NULL && (Flags[i] & IACE_IGNORENOCONTEXT)))
                    Expected = Old;
                ok(ContextOf(Windows[w]) == Expected, "flags %#lx, window %u: context %p, expected %p\n", Flags[i], w,
                   ContextOf(Windows[w]), Expected);
            }
        }
    }
    SetContexts(Windows, Default);
    ok(ImmDestroyContext(Custom), "ImmDestroyContext failed\n");
    DestroyWindow(Windows[0]);
}

START_TEST(ImeWindow)
{
    WNDCLASSW wc = {0};
    HINSTANCE instance = GetModuleHandleW(NULL);
    HWND parent, child, ime, explicitIme;
    HIMC context, custom, current;
    DWORD thread;
    UINT i, j;
    WCHAR description[80];

    ok(!ImmIsIME(NULL), "A null keyboard layout was reported as an IME\n");
    memset(description, 0xa5, sizeof(description));
    ok(ImmGetDescriptionW(NULL, description, _countof(description)) == 0, "A null layout returned an IME description\n");

    wc.lpfnWndProc = ImeParentProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"ImeWindowApiTest";
    if (!RegisterClassW(&wc))
    {
        skip("RegisterClassW failed: %lu\n", GetLastError());
        return;
    }

    for (i = 0; i < 32; ++i)
    {
        parent = CreateWindowW(wc.lpszClassName, L"IME parent", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, instance, NULL);
        ok(parent != NULL, "Iteration %u: parent creation failed: %lu\n", i, GetLastError());
        if (!parent) break;

        ime = ImmGetDefaultIMEWnd(parent);
        ok(ime != NULL && IsWindow(ime), "Iteration %u: default IME window missing: %lu\n", i, GetLastError());
        if (ime)
        {
            thread = GetWindowThreadProcessId(ime, NULL);
            ok(thread == GetCurrentThreadId(), "IME belongs to thread %lu\n", thread);
        }

        child = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 100, 20, parent, NULL, instance, NULL);
        ok(child != NULL, "Iteration %u: child creation failed: %lu\n", i, GetLastError());
        if (child) ok(ImmGetDefaultIMEWnd(child) == ime, "Parent and child have different default IME windows\n");

        context = ImmGetContext(parent);
        ok(context != NULL, "Iteration %u: default input context missing\n", i);
        if (context)
        {
            ok(ImmReleaseContext(parent, context), "Releasing the default context failed\n");
            for (j = 0; j < 16; ++j)
            {
                current = ImmGetContext(parent);
                ok(current == context, "Repeated context lookup returned %p instead of %p\n", current, context);
                ok(ImmReleaseContext(parent, current), "Repeated context release failed\n");
            }
        }

        custom = ImmCreateContext();
        ok(custom != NULL, "Creating an input context failed\n");
        if (custom)
        {
            ok(ImmAssociateContext(parent, custom) == context, "Associating a context did not return the previous context\n");
            current = ImmGetContext(parent);
            ok(current == custom, "Associated context was not returned: %p\n", current);
            if (current) ImmReleaseContext(parent, current);
            ok(ImmAssociateContext(parent, NULL) == custom, "Removing the association did not return the custom context\n");
            ok(ImmGetContext(parent) == NULL, "A disassociated window still has a context\n");
            ok(ImmAssociateContext(parent, context) == NULL, "Restoring the default context did not return NULL\n");
            ok(ImmDestroyContext(custom), "Destroying the custom context failed\n");
        }

        ok(ImmAssociateContextEx(parent, NULL, IACE_CHILDREN), "Disassociating the window tree failed\n");
        current = ImmGetContext(parent);
        ok(current == NULL, "IACE_CHILDREN left the parent the context %p\n", current);
        if (current) ImmReleaseContext(parent, current);
        if (child) ok(ImmGetContext(child) == NULL, "Child still has a context after disassociation\n");
        ok(ImmAssociateContextEx(parent, NULL, IACE_DEFAULT | IACE_CHILDREN), "Restoring the window tree failed\n");
        current = ImmGetContext(parent);
        ok(current == context, "Restoring the default context returned %p instead of %p\n", current, context);
        if (current) ImmReleaseContext(parent, current);

        explicitIme = CreateWindowW(L"IME", L"IME instance", WS_POPUP | WS_DISABLED, 0, 0, 0, 0, parent, NULL, instance, NULL);
        ok(explicitIme != NULL, "Iteration %u: explicit IME creation failed: %lu\n", i, GetLastError());
        if (explicitIme) ok(DestroyWindow(explicitIme), "DestroyWindow(IME) failed: %lu\n", GetLastError());

        ok(DestroyWindow(parent), "DestroyWindow(parent) failed: %lu\n", GetLastError());
        ok(!IsWindow(parent), "Destroyed parent remains valid\n");
    }
    Test_AssociateFlags(instance);
    ok(UnregisterClassW(wc.lpszClassName, instance), "UnregisterClassW failed: %lu\n", GetLastError());
}
