/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test environment assignment copying and vector coherence
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static BOOL SaveEnvironment(const wchar_t *Name, wchar_t **Saved)
{
    size_t Count;
    errno_t Result = _wdupenv_s(Saved, &Count, Name);

    ok(Result == 0, "could not save %ls: %d\n", Name, Result);
    return Result == 0;
}

static void RestoreEnvironment(const wchar_t *Name, wchar_t *Saved)
{
    const wchar_t *Value;
    errno_t Result = _wputenv_s(Name, Saved ? Saved : L"");

    ok(Result == 0, "could not restore %ls: %d\n", Name, Result);
    if (Result == 0)
    {
        Value = _wgetenv(Name);
        if (Saved && *Saved)
            ok(Value && !wcscmp(Value, Saved), "restored %ls differs\n", Name);
        else
            ok(Value == NULL, "restored %ls should be absent\n", Name);
    }
    free(Saved);
}

static BOOL ClearEnvironment(const char *Name, const wchar_t *WideName)
{
    errno_t Result = _wputenv_s(WideName, L"");
    const char *Value;
    const wchar_t *WideValue;

    ok(Result == 0, "could not clear %ls: %d\n", WideName, Result);
    if (Result != 0)
        return FALSE;
    Value = getenv(Name);
    WideValue = _wgetenv(WideName);
    ok(Value == NULL && WideValue == NULL, "cleared %ls is still present\n", WideName);
    return Value == NULL && WideValue == NULL;
}

static void TestCopySemantics(void)
{
    char Mutable[32] = "NTTESTENV_MUT=first";
    wchar_t *Saved = NULL;
    const char *Value;
    int Result;

    if (!SaveEnvironment(L"NTTESTENV_MUT", &Saved))
        return;
    if (ClearEnvironment("NTTESTENV_MUT", L"NTTESTENV_MUT"))
    {
        Result = _putenv(Mutable);
        ok(Result == 0, "mutable setup assignment failed: %d\n", Result);
        if (Result == 0)
        {
            strcpy(Mutable, "NTTESTENV_MUT=secnd");
            Value = getenv("NTTESTENV_MUT");
            ok(Value && !strcmp(Value, "first"), "copy semantics violated\n");
        }
    }
    RestoreEnvironment(L"NTTESTENV_MUT", Saved);
}

static void TestEnvironCoherence(void)
{
    wchar_t *Saved = NULL;
    int Found = 0;
    int Result;
    char **Entry;

    if (!SaveEnvironment(L"NTTESTENV_VEC", &Saved))
        return;
    if (ClearEnvironment("NTTESTENV_VEC", L"NTTESTENV_VEC"))
    {
        Result = _putenv("NTTESTENV_VEC=present");
        ok(Result == 0, "vector setup assignment failed: %d\n", Result);
        if (Result == 0)
        {
            for (Entry = _environ; Entry && *Entry; ++Entry)
            {
                if (!strncmp(*Entry, "NTTESTENV_VEC=", 14))
                {
                    Found = 1;
                    ok(!strcmp(*Entry, "NTTESTENV_VEC=present"), "vector entry %s\n", *Entry);
                    break;
                }
            }
            ok(Found == 1, "vector entry missing\n");
        }
    }
    RestoreEnvironment(L"NTTESTENV_VEC", Saved);
}

START_TEST(env_validation)
{
    TestCopySemantics();
    TestEnvironCoherence();
}
