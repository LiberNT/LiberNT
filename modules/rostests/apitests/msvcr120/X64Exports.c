/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for the functions that only the x64 C runtimes export
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <float.h>
#include <math.h>

static const char * const ExportNames[] =
{
    "_isnanf",
    "_nextafterf",
    "_scalbf",
    "setjmp",
    "__crtCapturePreviousContext",
};

static void TestRuntime(const char *DllName, BOOL HasCapture)
{
    int (__cdecl *pisnanf)(float);
    float (__cdecl *pnextafterf)(float, float);
    float (__cdecl *pscalbf)(float, LONG);
    void (__cdecl *pCapture)(CONTEXT *);
    HMODULE Module = LoadLibraryA(DllName);
    CONTEXT Context;
    float Value;
    ULONG i;

    if (!Module)
    {
        skip("%s is not installed\n", DllName);
        return;
    }

    for (i = 0; i < ARRAYSIZE(ExportNames) - !HasCapture; i++)
        ok(GetProcAddress(Module, ExportNames[i]) != NULL, "%s: %s not found\n", DllName, ExportNames[i]);

    pisnanf = (void *)GetProcAddress(Module, "_isnanf");
    if (pisnanf)
    {
        ok(pisnanf(NAN) != 0, "%s: NAN is a number\n", DllName);
        ok(pisnanf(INFINITY) == 0, "%s: INFINITY is not a number\n", DllName);
        ok(pisnanf(1.0f) == 0, "%s: 1 is not a number\n", DllName);
    }

    pnextafterf = (void *)GetProcAddress(Module, "_nextafterf");
    if (pnextafterf)
    {
        Value = pnextafterf(1.0f, 2.0f);
        ok(Value == 1.0f + FLT_EPSILON, "%s: got %.8e\n", DllName, Value);
        Value = pnextafterf(1.0f, 1.0f);
        ok(Value == 1.0f, "%s: got %.8e\n", DllName, Value);
    }

    pscalbf = (void *)GetProcAddress(Module, "_scalbf");
    if (pscalbf)
    {
        Value = pscalbf(1.5f, 3);
        ok(Value == 12.0f, "%s: got %.8e\n", DllName, Value);
        Value = pscalbf(1.0f, -2);
        ok(Value == 0.25f, "%s: got %.8e\n", DllName, Value);
    }

    pCapture = (void *)GetProcAddress(Module, "__crtCapturePreviousContext");
    if (HasCapture && pCapture)
    {
        ZeroMemory(&Context, sizeof(Context));
        pCapture(&Context);
        ok(Context.Rsp > (ULONG_PTR)&Context, "%s: Rsp = %I64x, context at %p\n", DllName, Context.Rsp, &Context);
    }

    FreeLibrary(Module);
}

START_TEST(X64Exports)
{
    TestRuntime("msvcr100.dll", FALSE);
    TestRuntime("msvcr110.dll", TRUE);
    TestRuntime("msvcr120.dll", TRUE);
    TestRuntime("msvcr120_app.dll", TRUE);
}
