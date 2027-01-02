/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the default input language and the unloading of keyboard layouts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

static HKL GetDefaultLayout(void)
{
    HKL Layout = NULL;

    ok(SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Layout, 0), "error %lu\n", GetLastError());
    return Layout;
}

static BOOL IsLoaded(HKL Layout)
{
    HKL Layouts[64];
    INT Count = GetKeyboardLayoutList(RTL_NUMBER_OF(Layouts), Layouts), Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Layouts[Index] == Layout)
            return TRUE;
    }
    return FALSE;
}

/* A layout the session does not have yet */
static HKL LoadNewLayout(void)
{
    static const struct { PCWSTR Name; ULONG Handle; } Candidates[] =
    {
        { L"0000040b", 0x040b040b }, { L"00000406", 0x04060406 }, { L"00000407", 0x04070407 }
    };
    UINT Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Candidates); Index++)
    {
        if (!IsLoaded(LongToHandle(Candidates[Index].Handle)))
            return LoadKeyboardLayoutW(Candidates[Index].Name, KLF_NOTELLSHELL);
    }
    return NULL;
}

START_TEST(DefaultInputLanguage)
{
    HKL Default = GetDefaultLayout(), Thread = GetKeyboardLayout(0), New, Unknown = LongToHandle(0x7ffe7ffe);

    ok(Default != NULL, "no default layout\n");
    ok(IsLoaded(Default), "the default layout %p is not loaded\n", Default);

    /* The session always keeps its default layout */
    ok_int(UnloadKeyboardLayout(Default), FALSE);
    ok(IsLoaded(Default), "the default layout %p is gone\n", Default);
    ok(GetDefaultLayout() == Default, "default %p\n", GetDefaultLayout());

    ok_int(SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &Unknown, 0), FALSE);
    ok(GetDefaultLayout() == Default, "default %p\n", GetDefaultLayout());

    New = LoadNewLayout();
    if (New == NULL)
    {
        skip("no layout to load\n");
        return;
    }
    ok(GetDefaultLayout() == Default, "loading changed the default to %p\n", GetDefaultLayout());
    ok_int(SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &New, 0), TRUE);
    ok(GetDefaultLayout() == New, "default %p, expected %p\n", GetDefaultLayout(), New);
    ok(GetKeyboardLayout(0) == Thread, "the thread moved to %p\n", GetKeyboardLayout(0));
    ok_int(UnloadKeyboardLayout(New), FALSE);
    ok(IsLoaded(New), "the new default layout is gone\n");

    ok_int(SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &Default, 0), TRUE);
    ok(GetDefaultLayout() == Default, "default %p\n", GetDefaultLayout());

    /* A thread that uses the layout goes on with one that is still loaded */
    ok(ActivateKeyboardLayout(New, 0) == Thread, "previous layout\n");
    ok(GetKeyboardLayout(0) == New, "layout %p\n", GetKeyboardLayout(0));
    ok_int(UnloadKeyboardLayout(New), TRUE);
    ok(!IsLoaded(New), "the layout is still loaded\n");
    ok(GetKeyboardLayout(0) != New && IsLoaded(GetKeyboardLayout(0)), "layout %p\n", GetKeyboardLayout(0));
    ok(GetDefaultLayout() == Default, "default %p\n", GetDefaultLayout());
    ActivateKeyboardLayout(Thread, 0);
}
