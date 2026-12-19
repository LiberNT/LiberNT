/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the std::locale::id objects exported by msvcp140
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

typedef size_t (__fastcall *PLOCALE_ID_OPERATOR)(void *This, void *Unused);

static const char *MoneyIdNames[] =
{
    "?id@?$moneypunct@D$0A@@std@@2V0locale@2@A",
    "?id@?$moneypunct@D$00@std@@2V0locale@2@A",
    "?id@?$moneypunct@_W$0A@@std@@2V0locale@2@A",
    "?id@?$moneypunct@_W$00@std@@2V0locale@2@A",
    "?id@?$money_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_get@_WV?$istreambuf_iterator@_WU?$char_traits@_W@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@_WV?$ostreambuf_iterator@_WU?$char_traits@_W@std@@@std@@@std@@2V0locale@2@A",
};

static const char NumpunctIdName[] = "?id@?$numpunct@D@std@@2V0locale@2@A";

static BOOL IsWritableData(HMODULE Module, const void *Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!VirtualQuery(Address, &Info, sizeof(Info)))
        return FALSE;
    if (Info.AllocationBase != (PVOID)Module)
        return FALSE;
    return (Info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0;
}

static size_t *GetLocaleId(HMODULE Module, const char *Name)
{
    size_t *Id = (size_t *)GetProcAddress(Module, Name);
    BOOL Writable;

    ok(Id != NULL, "%s is not exported\n", Name);
    if (!Id)
        return NULL;

    Writable = IsWritableData(Module, Id);
    ok(Writable, "%s is not writable data of the module\n", Name);
    return Writable ? Id : NULL;
}

START_TEST(LocaleIds)
{
    HMODULE Module;
    PLOCALE_ID_OPERATOR IdOperator;
    size_t *NumpunctId;
    size_t *MoneyIds[ARRAYSIZE(MoneyIdNames)];
    size_t Values[ARRAYSIZE(MoneyIdNames)];
    size_t NumpunctValue;
    ULONG i, j;

    Module = LoadLibraryW(L"msvcp140.dll");
    ok(Module != NULL, "LoadLibraryW(msvcp140.dll) failed, error %lu\n", GetLastError());
    if (!Module)
        return;

    IdOperator = (PLOCALE_ID_OPERATOR)GetProcAddress(Module,
        sizeof(void *) == 8 ? "??Bid@locale@std@@QEAA_KXZ" : "??Bid@locale@std@@QAEIXZ");
    ok(IdOperator != NULL, "locale::id::operator size_t is not exported\n");

    NumpunctId = GetLocaleId(Module, NumpunctIdName);
    for (i = 0; i < ARRAYSIZE(MoneyIdNames); i++)
        MoneyIds[i] = GetLocaleId(Module, MoneyIdNames[i]);

    if (!IdOperator || !NumpunctId)
    {
        FreeLibrary(Module);
        return;
    }

    NumpunctValue = IdOperator(NumpunctId, NULL);
    ok(NumpunctValue != 0, "numpunct<char>::id is 0\n");

    for (i = 0; i < ARRAYSIZE(MoneyIdNames); i++)
    {
        Values[i] = 0;
        if (!MoneyIds[i])
            continue;

        Values[i] = IdOperator(MoneyIds[i], NULL);
        ok(Values[i] != 0, "%s: id is 0\n", MoneyIdNames[i]);
        ok(*MoneyIds[i] == Values[i], "%s: stored %Iu, returned %Iu\n", MoneyIdNames[i], *MoneyIds[i], Values[i]);
        ok(IdOperator(MoneyIds[i], NULL) == Values[i], "%s: id changed on the second call\n", MoneyIdNames[i]);
        ok(Values[i] != NumpunctValue, "%s: id %Iu is the numpunct<char> id\n", MoneyIdNames[i], Values[i]);
    }

    for (i = 0; i < ARRAYSIZE(MoneyIdNames); i++)
    {
        for (j = i + 1; j < ARRAYSIZE(MoneyIdNames); j++)
        {
            if (Values[i] && Values[j])
                ok(Values[i] != Values[j], "%s and %s share id %Iu\n", MoneyIdNames[i], MoneyIdNames[j], Values[i]);
        }
    }

    FreeLibrary(Module);
}
